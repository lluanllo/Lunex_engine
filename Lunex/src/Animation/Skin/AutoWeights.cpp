#include "stpch.h"
#include "AutoWeights.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <cmath>
#include <numeric>
#include <thread>
#include <unordered_map>

namespace Lunex::Anim {

	glm::vec3 ClosestOnSegment(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b) {
		const glm::vec3 ab = b - a;
		const float len2 = glm::dot(ab, ab);
		if (len2 <= 1e-20f) return a;
		const float t = std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f);
		return a + ab * t;
	}

	namespace {

		// ------------------------------------------------------------------ welded surface

		struct Surface {
			std::vector<glm::vec3> Points;
			std::vector<glm::uvec3> Triangles;
			std::vector<std::vector<uint32_t>> Weld;   // [mesh][vertex] -> point
		};

		Surface Weld(const std::vector<AutoWeightMesh>& meshes) {
			Surface s;
			glm::vec3 lo(1e30f), hi(-1e30f);
			for (const auto& m : meshes)
				if (m.Positions) for (const glm::vec3& p : *m.Positions) { lo = glm::min(lo, p); hi = glm::max(hi, p); }
			const float diagonal = glm::length(hi - lo);
			const float cell = std::max(diagonal * 1e-5f, 1e-7f);
			auto key = [&](const glm::ivec3& c) {
				return (static_cast<int64_t>(c.x) * 73856093) ^ (static_cast<int64_t>(c.y) * 19349663) ^ (static_cast<int64_t>(c.z) * 83492791);
			};
			std::unordered_multimap<int64_t, uint32_t> grid;
			s.Weld.resize(meshes.size());
			for (size_t m = 0; m < meshes.size(); m++) {
				if (!meshes[m].Positions) continue;
				const auto& positions = *meshes[m].Positions;
				s.Weld[m].resize(positions.size());
				for (size_t v = 0; v < positions.size(); v++) {
					const glm::vec3& p = positions[v];
					const glm::ivec3 c = glm::ivec3(glm::floor(p / cell));
					int found = -1;
					for (int dx = -1; dx <= 1 && found < 0; dx++) for (int dy = -1; dy <= 1 && found < 0; dy++) for (int dz = -1; dz <= 1 && found < 0; dz++) {
						auto range = grid.equal_range(key(c + glm::ivec3(dx, dy, dz)));
						for (auto it = range.first; it != range.second; ++it)
							if (glm::length(s.Points[it->second] - p) <= cell) { found = static_cast<int>(it->second); break; }
					}
					if (found < 0) {
						found = static_cast<int>(s.Points.size());
						s.Points.push_back(p);
						grid.emplace(key(c), static_cast<uint32_t>(found));
					}
					s.Weld[m][v] = static_cast<uint32_t>(found);
				}
				if (!meshes[m].Indices) continue;
				const auto& indices = *meshes[m].Indices;
				for (size_t i = 0; i + 2 < indices.size(); i += 3) {
					if (indices[i] >= positions.size() || indices[i + 1] >= positions.size() || indices[i + 2] >= positions.size()) continue;
					const glm::uvec3 t(s.Weld[m][indices[i]], s.Weld[m][indices[i + 1]], s.Weld[m][indices[i + 2]]);
					if (t.x == t.y || t.y == t.z || t.x == t.z) continue;
					s.Triangles.push_back(t);
				}
			}
			return s;
		}

		// ------------------------------------------------------------------ triangle BVH (visibility)

		class TriangleBvh {
		public:
			explicit TriangleBvh(const Surface& s) : m_S(s) {
				m_Order.resize(s.Triangles.size());
				std::iota(m_Order.begin(), m_Order.end(), 0u);
				m_Centers.resize(s.Triangles.size());
				for (size_t i = 0; i < s.Triangles.size(); i++) {
					const glm::uvec3& t = s.Triangles[i];
					m_Centers[i] = (s.Points[t.x] + s.Points[t.y] + s.Points[t.z]) / 3.0f;
				}
				if (!m_Order.empty()) { m_Nodes.push_back({}); Build(0, 0, static_cast<uint32_t>(m_Order.size())); }
			}

			// Does the segment a-b cross a triangle that does not touch 'skip'?
			bool Blocked(const glm::vec3& a, const glm::vec3& b, uint32_t skip) const {
				if (m_Nodes.empty()) return false;
				const glm::vec3 d = b - a;
				uint32_t stack[64];
				int top = 0;
				stack[top++] = 0;
				while (top > 0) {
					const Node& n = m_Nodes[stack[--top]];
					if (!HitsBox(a, d, n.Lo, n.Hi)) continue;
					if (n.Count > 0) {
						for (uint32_t i = n.First; i < n.First + n.Count; i++) {
							const glm::uvec3& t = m_S.Triangles[m_Order[i]];
							if (t.x == skip || t.y == skip || t.z == skip) continue;
							if (Crosses(a, d, m_S.Points[t.x], m_S.Points[t.y], m_S.Points[t.z])) return true;
						}
					}
					else if (top < 62) {
						stack[top++] = n.Left;
						stack[top++] = n.Left + 1;
					}
				}
				return false;
			}

		private:
			struct Node { glm::vec3 Lo, Hi; uint32_t Left = 0, First = 0, Count = 0; };

			void Build(uint32_t slot, uint32_t first, uint32_t count) {
				glm::vec3 lo(1e30f), hi(-1e30f), clo(1e30f), chi(-1e30f);
				for (uint32_t i = first; i < first + count; i++) {
					const glm::uvec3& t = m_S.Triangles[m_Order[i]];
					for (uint32_t v : { t.x, t.y, t.z }) { lo = glm::min(lo, m_S.Points[v]); hi = glm::max(hi, m_S.Points[v]); }
					clo = glm::min(clo, m_Centers[m_Order[i]]);
					chi = glm::max(chi, m_Centers[m_Order[i]]);
				}
				m_Nodes[slot].Lo = lo;
				m_Nodes[slot].Hi = hi;
				const glm::vec3 extent = chi - clo;
				if (count <= 4 || std::max({ extent.x, extent.y, extent.z }) <= 0.0f) {
					m_Nodes[slot].First = first;
					m_Nodes[slot].Count = count;
					return;
				}
				const int axis = extent.x > extent.y ? (extent.x > extent.z ? 0 : 2) : (extent.y > extent.z ? 1 : 2);
				const uint32_t half = count / 2;
				std::nth_element(m_Order.begin() + first, m_Order.begin() + first + half, m_Order.begin() + first + count,
					[&](uint32_t a, uint32_t b) { return m_Centers[a][axis] < m_Centers[b][axis]; });
				// Children next to each other: Left and Left + 1
				const uint32_t left = static_cast<uint32_t>(m_Nodes.size());
				m_Nodes.push_back({});
				m_Nodes.push_back({});
				m_Nodes[slot].Left = left;
				Build(left, first, half);
				Build(left + 1, first + half, count - half);
			}

			// Segment a + d*t, t in [0, 1], against a box. An axis the segment does not move along
			// is only a test of where it is (a 1/0 there would turn a segment lying on a face into a miss)
			static bool HitsBox(const glm::vec3& a, const glm::vec3& d, const glm::vec3& lo, const glm::vec3& hi) {
				float enter = 0.0f, leave = 1.0f;
				for (int k = 0; k < 3; k++) {
					if (std::abs(d[k]) < 1e-20f) {
						if (a[k] < lo[k] || a[k] > hi[k]) return false;
						continue;
					}
					float t0 = (lo[k] - a[k]) / d[k], t1 = (hi[k] - a[k]) / d[k];
					if (t0 > t1) std::swap(t0, t1);
					enter = std::max(enter, t0);
					leave = std::min(leave, t1);
					if (enter > leave) return false;
				}
				return true;
			}

			// Segment a + d*t, t in (0, 1), against a triangle (Moller-Trumbore)
			static bool Crosses(const glm::vec3& a, const glm::vec3& d, const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2) {
				const glm::vec3 e1 = p1 - p0, e2 = p2 - p0;
				const glm::vec3 h = glm::cross(d, e2);
				const float det = glm::dot(e1, h);
				if (std::abs(det) < 1e-20f) return false;
				const float f = 1.0f / det;
				const glm::vec3 s = a - p0;
				const float u = f * glm::dot(s, h);
				// A little past the edges: a line through an edge or a corner of the surface is blocked
				constexpr float kEdge = 1e-4f;
				if (u < -kEdge || u > 1.0f + kEdge) return false;
				const glm::vec3 q = glm::cross(s, e1);
				const float v = f * glm::dot(d, q);
				if (v < -kEdge || u + v > 1.0f + kEdge) return false;
				const float t = f * glm::dot(e2, q);
				return t > 1e-4f && t < 1.0f - 1e-4f;
			}

			const Surface& m_S;
			std::vector<uint32_t> m_Order;
			std::vector<glm::vec3> m_Centers;
			std::vector<Node> m_Nodes;
		};

		// ------------------------------------------------------------------ sparse symmetric system

		struct Sparse {
			std::vector<uint32_t> RowStart, Columns;
			std::vector<double> Values;
			std::vector<double> Diagonal;

			void Multiply(const std::vector<double>& x, std::vector<double>& y) const {
				const size_t n = Diagonal.size();
				for (size_t i = 0; i < n; i++) {
					double sum = Diagonal[i] * x[i];
					for (uint32_t k = RowStart[i]; k < RowStart[i + 1]; k++) sum += Values[k] * x[Columns[k]];
					y[i] = sum;
				}
			}
		};

		// Cotangent stiffness C (off-diagonal and diagonal) and lumped vertex areas
		void Laplacian(const Surface& s, Sparse& C, std::vector<double>& area) {
			const size_t n = s.Points.size();
			area.assign(n, 0.0);
			std::vector<std::unordered_map<uint32_t, double>> rows(n);
			auto cot = [](const glm::dvec3& a, const glm::dvec3& b) {
				const double sine = glm::length(glm::cross(a, b));
				return sine > 1e-30 ? glm::dot(a, b) / sine : 0.0;
			};
			for (const glm::uvec3& t : s.Triangles) {
				const uint32_t id[3] = { t.x, t.y, t.z };
				const glm::dvec3 p[3] = { s.Points[t.x], s.Points[t.y], s.Points[t.z] };
				const double a = 0.5 * glm::length(glm::cross(p[1] - p[0], p[2] - p[0]));
				for (int k = 0; k < 3; k++) area[id[k]] += a / 3.0;
				for (int k = 0; k < 3; k++) {
					// The angle at k weighs the opposite edge (i, j)
					const int i = (k + 1) % 3, j = (k + 2) % 3;
					const double w = 0.5 * std::clamp(cot(p[i] - p[k], p[j] - p[k]), -1e4, 1e4);
					rows[id[i]][id[j]] -= w;
					rows[id[j]][id[i]] -= w;
				}
			}
			C.RowStart.assign(n + 1, 0);
			C.Diagonal.assign(n, 0.0);
			for (size_t i = 0; i < n; i++) C.RowStart[i + 1] = C.RowStart[i] + static_cast<uint32_t>(rows[i].size());
			C.Columns.resize(C.RowStart[n]);
			C.Values.resize(C.RowStart[n]);
			for (size_t i = 0; i < n; i++) {
				uint32_t at = C.RowStart[i];
				for (const auto& [j, w] : rows[i]) {
					C.Columns[at] = j;
					C.Values[at++] = w;
					C.Diagonal[i] -= w;
				}
				// A point of no triangle still needs a positive area to solve
				if (area[i] <= 0.0) area[i] = 1e-12;
			}
		}

		// Jacobi preconditioned conjugate gradient; returns iterations
		int Solve(const Sparse& A, const std::vector<double>& b, std::vector<double>& x, int maxIterations, double tolerance) {
			const size_t n = b.size();
			std::vector<double> r(n), z(n), p(n), q(n);
			A.Multiply(x, q);
			// Residuals are measured scaled by the diagonal: a point on a bone has an enormous heat
			// term that would otherwise decide alone when to stop
			double bNorm = 0.0;
			for (size_t i = 0; i < n; i++) { r[i] = b[i] - q[i]; bNorm += b[i] * b[i] / A.Diagonal[i]; }
			bNorm = std::sqrt(bNorm);
			if (bNorm <= 0.0) { std::fill(x.begin(), x.end(), 0.0); return 0; }
			double rz = 0.0;
			for (size_t i = 0; i < n; i++) { z[i] = r[i] / A.Diagonal[i]; p[i] = z[i]; rz += r[i] * z[i]; }
			int it = 0;
			for (; it < maxIterations; it++) {
				if (std::sqrt(std::max(rz, 0.0)) <= tolerance * bNorm) break;
				A.Multiply(p, q);
				double pq = 0.0;
				for (size_t i = 0; i < n; i++) pq += p[i] * q[i];
				if (pq <= 0.0) break;
				const double alpha = rz / pq;
				double rzNext = 0.0;
				for (size_t i = 0; i < n; i++) {
					x[i] += alpha * p[i];
					r[i] -= alpha * q[i];
					z[i] = r[i] / A.Diagonal[i];
					rzNext += r[i] * z[i];
				}
				const double beta = rzNext / rz;
				rz = rzNext;
				for (size_t i = 0; i < n; i++) p[i] = z[i] + beta * p[i];
			}
			return it;
		}

		// The final per-vertex list: drop the small ones (with Blender's soft limit), keep the largest, normalize
		VertexWeights Finish(std::vector<std::pair<int, float>>& raw, const AutoWeightOptions& o) {
			const float start = o.Threshold * 2.0f, end = o.Threshold;
			VertexWeights v;
			for (auto& [g, w] : raw) {
				if (w <= end) continue;
				if (w < start) w *= (w - end) / (start - end);
				if (w > 0.0f) v.push_back({ g, w });
			}
			std::sort(v.begin(), v.end(), [](const Influence& a, const Influence& b) { return a.Weight > b.Weight; });
			if (o.MaxInfluences > 0 && static_cast<int>(v.size()) > o.MaxInfluences) v.resize(static_cast<size_t>(o.MaxInfluences));
			float sum = 0.0f;
			for (const Influence& i : v) sum += i.Weight;
			if (sum > 0.0f) for (Influence& i : v) i.Weight /= sum;
			return v;
		}
	}

	SkinWeights ComputeAutomaticWeights(const std::vector<AutoWeightMesh>& meshes, const std::vector<BoneSegment>& bones,
		const AutoWeightOptions& options, AutoWeightReport* report) {
		const auto started = std::chrono::steady_clock::now();
		SkinWeights out;
		for (const BoneSegment& b : bones) out.Groups.push_back(b.Name);
		out.Meshes.resize(meshes.size());
		for (size_t m = 0; m < meshes.size(); m++) out.Meshes[m].resize(meshes[m].Positions ? meshes[m].Positions->size() : 0);
		if (bones.empty()) return out;

		const Surface s = Weld(meshes);
		const size_t n = s.Points.size();
		const size_t boneCount = bones.size();

		// Distance from every point to every bone, and which bones it sees
		// Normals of the welded surface (area weighted)
		std::vector<glm::vec3> normal(n, glm::vec3(0.0f));
		for (const glm::uvec3& t : s.Triangles) {
			const glm::vec3 fn = glm::cross(s.Points[t.y] - s.Points[t.x], s.Points[t.z] - s.Points[t.x]);
			normal[t.x] += fn; normal[t.y] += fn; normal[t.z] += fn;
		}
		for (auto& nv : normal) { const float l = glm::length(nv); nv = l > 1e-20f ? nv / l : glm::vec3(0.0f); }

		// Pieces of mesh (connected by triangles); a closed piece wound inside out gets its normals
		// turned outwards (its signed volume is negative)
		std::vector<uint32_t> piece(n);
		std::iota(piece.begin(), piece.end(), 0u);
		auto root = [&](uint32_t x) { while (piece[x] != x) { piece[x] = piece[piece[x]]; x = piece[x]; } return x; };
		for (const glm::uvec3& t : s.Triangles) { piece[root(t.x)] = root(t.y); piece[root(t.y)] = root(t.z); }
		{
			std::vector<double> volume(n, 0.0);
			for (const glm::uvec3& t : s.Triangles)
				volume[root(t.x)] += glm::dot(glm::dvec3(s.Points[t.x]), glm::cross(glm::dvec3(s.Points[t.y]), glm::dvec3(s.Points[t.z])));
			for (size_t i = 0; i < n; i++) if (volume[root(static_cast<uint32_t>(i))] < 0.0) normal[i] = -normal[i];
		}

		// Blender's distance to a bone: shorter for a bone behind the surface (the point's normal
		// points away from it, a bone inside the body), longer for one in front
		std::vector<float> distance(n * boneCount);
		for (size_t i = 0; i < n; i++)
			for (size_t b = 0; b < boneCount; b++) {
				const glm::vec3 away = s.Points[i] - ClosestOnSegment(s.Points[i], bones[b].Head, bones[b].Tail);
				const float d = glm::length(away);
				const float cosine = d > 1e-12f ? glm::dot(away / d, normal[i]) : 1.0f;
				distance[i * boneCount + b] = options.Mode == AutoWeightMode::Heat ? d / (0.5f * (cosine + 1.001f)) : d;
			}

		// Per point: the nearest visible bones (ties within 0.01%) share its heat source
		std::vector<std::vector<int>> nearest(n);
		std::vector<char> blind(n, 0);   // sees no bone
		std::vector<double> minDistance(n, 0.0);
		size_t unreached = 0;
		{
			const bool visibility = options.Visibility && options.Mode == AutoWeightMode::Heat && !s.Triangles.empty();
			const TriangleBvh bvh(s);
			const unsigned threads = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
			std::atomic<size_t> next{ 0 }, missed{ 0 };
			auto work = [&] {
				std::vector<int> order(boneCount);
				for (;;) {
					const size_t i = next.fetch_add(1);
					if (i >= n) break;
					const float* d = &distance[i * boneCount];
					std::iota(order.begin(), order.end(), 0);
					std::sort(order.begin(), order.end(), [&](int a, int b) { return d[a] < d[b]; });
					// Only the nearest bones (ties within 0.01%), and only those it sees, are its heat
					// source; a farther bone is never one (Blender's heat_set_H)
					float best = d[order[0]];
					for (int b : order) {
						if (d[b] > best * (1.0f + 1e-4f)) break;
						if (visibility) {
							const glm::vec3 from = ClosestOnSegment(s.Points[i], bones[b].Head, bones[b].Tail);
							if (bvh.Blocked(from, s.Points[i], static_cast<uint32_t>(i))) continue;
						}
						nearest[i].push_back(b);
					}
					if (nearest[i].empty()) {
						// Sees no bone (behind another part of the surface): heat reaches it over the
						// surface; the nearest bone is only a last resort
						nearest[i].push_back(order[0]);
						best = d[order[0]];
						blind[i] = 1;
						missed++;
					}
					// The heat's strength from the plain distance (the weighting above only picks the bone)
					const int source = nearest[i][0];
					minDistance[i] = std::max(static_cast<double>(glm::length(s.Points[i] - ClosestOnSegment(s.Points[i], bones[static_cast<size_t>(source)].Head, bones[static_cast<size_t>(source)].Tail))), 1e-4);
					(void)best;
				}
			};
			std::vector<std::thread> pool;
			for (unsigned t = 1; t < threads; t++) pool.emplace_back(work);
			work();
			for (auto& t : pool) t.join();
			unreached = missed.load();
		}

		// Raw weights per point: [point] -> (bone, weight)
		std::vector<std::vector<std::pair<int, float>>> raw(n);
		int maxIterations = 0;

		if (options.Mode == AutoWeightMode::Nearest) {
			for (size_t i = 0; i < n; i++) raw[i].push_back({ nearest[i][0], 1.0f });
		}
		else if (options.Mode == AutoWeightMode::Distance) {
			for (size_t i = 0; i < n; i++) {
				const float* d = &distance[i * boneCount];
				const float dMin = std::max(static_cast<float>(minDistance[i]), 1e-4f);
				for (size_t b = 0; b < boneCount; b++) {
					if (d[b] > dMin * 2.0f) continue;
					const float r = std::max(d[b], 1e-4f) / dMin;
					raw[i].push_back({ static_cast<int>(b), 1.0f / (r * r * r * r) });
				}
				float sum = 0.0f;
				for (auto& [g, w] : raw[i]) sum += w;
				for (auto& [g, w] : raw[i]) w /= sum;
			}
		}
		else {
			// (C + M H) w_b = M H p_b: the heat equilibrium with every point warmed by its nearest bone
			Sparse A;
			std::vector<double> area;
			Laplacian(s, A, area);
			// Points that see no bone take no heat of their own: it reaches them over the surface
			// (as Blender does), unless their whole piece of mesh sees no bone at all
			std::vector<char> pieceSees(n, 0);
			for (size_t i = 0; i < n; i++) if (!blind[i]) pieceSees[root(static_cast<uint32_t>(i))] = 1;
			std::vector<char> cold(n, 0);
			for (size_t i = 0; i < n; i++) cold[i] = blind[i] && pieceSees[root(static_cast<uint32_t>(i))] && A.Diagonal[i] > 0.0;
			std::vector<double> mh(n);
			for (size_t i = 0; i < n; i++) {
				const double h = cold[i] ? 0.0 : static_cast<double>(nearest[i].size()) / (minDistance[i] * minDistance[i]);
				mh[i] = area[i] * h;
				A.Diagonal[i] += mh[i];
				if (A.Diagonal[i] <= 0.0) A.Diagonal[i] = 1e-12;
			}
			// Which bones reach which points: only bones that are someone's nearest have heat
			std::vector<std::vector<uint32_t>> sources(boneCount);
			for (size_t i = 0; i < n; i++) if (!cold[i]) for (int b : nearest[i]) sources[static_cast<size_t>(b)].push_back(static_cast<uint32_t>(i));

			std::vector<std::vector<float>> solution(boneCount);
			std::atomic<size_t> next{ 0 };
			std::atomic<int> most{ 0 };
			auto work = [&] {
				std::vector<double> rhs(n), x(n);
				for (;;) {
					const size_t b = next.fetch_add(1);
					if (b >= boneCount) break;
					if (sources[b].empty()) continue;
					std::fill(rhs.begin(), rhs.end(), 0.0);
					std::fill(x.begin(), x.end(), 0.0);
					for (uint32_t i : sources[b]) {
						const double p = 1.0 / static_cast<double>(nearest[i].size());
						rhs[i] = mh[i] * p;
						x[i] = p;
					}
					const int it = Solve(A, rhs, x, options.MaxIterations, options.Tolerance);
					int seen = most.load();
					while (it > seen && !most.compare_exchange_weak(seen, it)) {}
					solution[b].resize(n);
					for (size_t i = 0; i < n; i++) solution[b][i] = static_cast<float>(std::clamp(x[i], 0.0, 1.0));
				}
			};
			const unsigned threads = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
			std::vector<std::thread> pool;
			for (unsigned t = 1; t < threads; t++) pool.emplace_back(work);
			work();
			for (auto& t : pool) t.join();
			maxIterations = most.load();
			for (size_t b = 0; b < boneCount; b++) {
				if (solution[b].empty()) continue;
				for (size_t i = 0; i < n; i++)
					if (solution[b][i] > 0.0f) raw[i].push_back({ static_cast<int>(b), solution[b][i] });
			}
		}

		// Points back to the vertices of each submesh
		std::vector<VertexWeights> finished(n);
		for (size_t i = 0; i < n; i++) {
			finished[i] = Finish(raw[i], options);
			// Everything dropped (far from all bones): all to the nearest
			if (finished[i].empty()) finished[i].push_back({ nearest[i][0], 1.0f });
		}
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < out.Meshes[m].size(); v++) out.Meshes[m][v] = finished[s.Weld[m][v]];

		if (report) {
			report->Vertices = n;
			report->Triangles = s.Triangles.size();
			report->Unreached = unreached;
			report->MaxIterationsUsed = maxIterations;
			report->Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
		}
		return out;
	}
}
