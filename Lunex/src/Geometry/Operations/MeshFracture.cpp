#include "stpch.h"
#include "MeshFracture.h"

#include "Geometry/Data/GeoMath.h"
#include "Core/JobSystem/JobSystem.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <unordered_map>

namespace Lunex::Geo {

	namespace {

		struct Plane {
			glm::vec3 N{ 0.0f };
			float D = 0.0f;
			float Side(const glm::vec3& p) const { return glm::dot(N, p) - D; }   // > 0: outside
		};

		// A triangle of the mesh, with the points its neighbours share
		struct Triangle {
			int Part = 0;
			uint32_t Corner[3]{};   // vertices of its part
			int Point[3]{};         // welded
			glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		};

		struct Source {
			const std::vector<FracturePart>* Parts = nullptr;
			std::vector<glm::vec3> Points;
			std::vector<Triangle> Triangles;
			glm::vec3 Min{ std::numeric_limits<float>::max() }, Max{ -std::numeric_limits<float>::max() };
			float Size = 1.0f;
			bool Closed = true;
		};

		using Polygon = std::vector<glm::vec3>;
		struct SurfacePolygon { int Part = 0; std::vector<Vertex> Corners; };
		struct Cut { int Other = -1; glm::vec3 Normal{ 0.0f }; Polygon Corners; };   // out of the cell it belongs to
		struct Cell {
			std::vector<SurfacePolygon> Surface;
			std::vector<Cut> Cuts;                 // only with the cells after it: the other one has the same faces turned
			std::vector<int> Neighbours;
		};

		Vertex Mix(const Vertex& a, const Vertex& b, float t) {
			Vertex v = a;
			v.Position = glm::mix(a.Position, b.Position, t);
			v.Normal = glm::mix(a.Normal, b.Normal, t);
			v.TexCoords = glm::mix(a.TexCoords, b.TexCoords, t);
			v.Tangent = glm::mix(a.Tangent, b.Tangent, t);
			v.Bitangent = glm::mix(a.Bitangent, b.Bitangent, t);
			v.TexCoords1 = glm::mix(a.TexCoords1, b.TexCoords1, t);
			v.Color = glm::mix(a.Color, b.Color, t);
			return v;
		}
		glm::vec3 Mix(const glm::vec3& a, const glm::vec3& b, float t) { return glm::mix(a, b, t); }
		const glm::vec3& PositionOf(const Vertex& v) { return v.Position; }
		const glm::vec3& PositionOf(const glm::vec3& v) { return v; }

		// What is behind the plane (Sutherland-Hodgman)
		template<typename T>
		void Clip(std::vector<T>& polygon, const Plane& plane, std::vector<T>& scratch) {
			scratch.clear();
			const size_t n = polygon.size();
			for (size_t i = 0; i < n; i++) {
				const T& a = polygon[i];
				const T& b = polygon[(i + 1) % n];
				const float da = plane.Side(PositionOf(a)), db = plane.Side(PositionOf(b));
				if (da <= 0.0f) scratch.push_back(a);
				if ((da <= 0.0f) != (db <= 0.0f)) scratch.push_back(Mix(a, b, da / (da - db)));
			}
			polygon.swap(scratch);
			if (polygon.size() < 3) polygon.clear();
		}

		Source Weld(const std::vector<FracturePart>& parts) {
			Source s;
			s.Parts = &parts;
			for (const FracturePart& part : parts)
				for (const Vertex& v : part.Vertices) { s.Min = glm::min(s.Min, v.Position); s.Max = glm::max(s.Max, v.Position); }
			s.Size = std::max(glm::length(s.Max - s.Min), 1e-6f);
			const float grid = s.Size * 1e-5f;
			std::map<std::tuple<int64_t, int64_t, int64_t>, int> welded;
			std::map<std::pair<int, int>, int> edges;   // how many times each way: a closed mesh goes once each
			for (size_t p = 0; p < parts.size(); p++) {
				std::vector<int> points(parts[p].Vertices.size());
				for (size_t v = 0; v < points.size(); v++) {
					const glm::vec3 g = (parts[p].Vertices[v].Position - s.Min) / grid;
					auto [it, added] = welded.try_emplace({ std::llround(g.x), std::llround(g.y), std::llround(g.z) }, static_cast<int>(s.Points.size()));
					if (added) s.Points.push_back(parts[p].Vertices[v].Position);
					points[v] = it->second;
				}
				const auto& indices = parts[p].Indices;
				for (size_t i = 0; i + 2 < indices.size(); i += 3) {
					Triangle t;
					t.Part = static_cast<int>(p);
					for (int k = 0; k < 3; k++) { t.Corner[k] = indices[i + k]; t.Point[k] = points[indices[i + k]]; }
					if (t.Point[0] == t.Point[1] || t.Point[1] == t.Point[2] || t.Point[2] == t.Point[0]) continue;
					const glm::vec3 &a = s.Points[t.Point[0]], &b = s.Points[t.Point[1]], &c = s.Points[t.Point[2]];
					t.Min = glm::min(a, glm::min(b, c));
					t.Max = glm::max(a, glm::max(b, c));
					s.Triangles.push_back(t);
					for (int k = 0; k < 3; k++) edges[{ t.Point[k], t.Point[(k + 1) % 3] }]++;
				}
			}
			for (const auto& [edge, count] : edges) {
				const auto back = edges.find({ edge.second, edge.first });
				if (back == edges.end() || back->second != count) { s.Closed = false; break; }
			}
			return s;
		}

		// ---- Where the pieces are ----

		// How many times a ray that goes up meets the surface: inside when it is odd
		bool Inside(const Source& s, const glm::vec3& p) {
			bool inside = false;
			for (const Triangle& t : s.Triangles) {
				if (p.x < t.Min.x || p.x > t.Max.x || p.z < t.Min.z || p.z > t.Max.z || p.y > t.Max.y) continue;
				const glm::vec3 &a = s.Points[t.Point[0]], &b = s.Points[t.Point[1]], &c = s.Points[t.Point[2]];
				const auto side = [&p](const glm::vec3& u, const glm::vec3& v) { return (v.x - u.x) * (p.z - u.z) - (v.z - u.z) * (p.x - u.x); };
				const float wc = side(a, b), wa = side(b, c), wb = side(c, a), sum = wa + wb + wc;
				if (sum == 0.0f || (wa < 0.0f) != (sum < 0.0f) || (wb < 0.0f) != (sum < 0.0f) || (wc < 0.0f) != (sum < 0.0f)) continue;
				if ((wa * a.y + wb * b.y + wc * c.y) / sum > p.y) inside = !inside;
			}
			return inside;
		}

		struct Random {
			uint32_t Seed, Count = 0;
			float Next() { return GeoMath::HashFloat(Seed, Count++, 0x51u); }
			glm::vec3 In(const glm::vec3& lo, const glm::vec3& hi) { const float x = Next(), y = Next(), z = Next(); return lo + glm::vec3(x, y, z) * (hi - lo); }
		};

		std::vector<glm::vec3> Sites(const Source& s, const FractureSettings& settings, int count) {
			Random random{ GeoMath::Hash(settings.Seed + 1u, 0x9d2cu) };
			const auto inside = [&](auto&& propose) {
				glm::vec3 p(0.0f);
				for (int attempt = 0; attempt < 24; attempt++) {
					p = propose();
					if (Inside(s, p)) break;
				}
				return p;
			};
			const auto anywhere = [&] { return random.In(s.Min, s.Max); };
			std::vector<glm::vec3> sites;
			sites.reserve(count);
			if (settings.Shape == FractureSettings::Pattern::Clustered) {
				std::vector<glm::vec3> centers;
				for (int i = 0; i < std::max(2, count / 14); i++) centers.push_back(inside(anywhere));
				while (static_cast<int>(sites.size()) < count)
					sites.push_back(inside([&] {
						if (random.Next() < 0.15f) return anywhere();
						const glm::vec3 center = centers[std::min(static_cast<size_t>(random.Next() * centers.size()), centers.size() - 1)];
						const float reach = random.Next();
						return center + random.In(glm::vec3(-0.5f), glm::vec3(0.5f)) * s.Size * 0.45f * reach * reach;
					}));
				return sites;
			}
			// Each one the farthest from the others out of a few: sizes stay alike without being a grid
			while (static_cast<int>(sites.size()) < count) {
				glm::vec3 best(0.0f);
				float away = -1.0f;
				for (int candidate = 0; candidate < 8; candidate++) {
					const glm::vec3 p = inside(anywhere);
					float nearest = std::numeric_limits<float>::max();
					for (const glm::vec3& other : sites) { const glm::vec3 d = other - p; nearest = std::min(nearest, glm::dot(d, d)); }
					if (nearest > away) { away = nearest; best = p; }
				}
				sites.push_back(best);
			}
			return sites;
		}

		// ---- The mesh cut by a plane ----

		using Polygon2D = std::vector<glm::vec2>;
		float Cross(const glm::vec2& a, const glm::vec2& b, const glm::vec2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
		float AreaOf(const Polygon2D& p) {
			float area = 0.0f;
			for (size_t i = 0; i < p.size(); i++) { const glm::vec2 &a = p[i], &b = p[(i + 1) % p.size()]; area += a.x * b.y - b.x * a.y; }
			return area * 0.5f;
		}
		bool Contains(const Polygon2D& polygon, const glm::vec2& p) {
			bool inside = false;
			for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
				const glm::vec2 &a = polygon[i], &b = polygon[j];
				if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
			}
			return inside;
		}

		// A hole joined to the polygon around it by the shortest way between two of their corners that crosses nothing
		void Bridge(Polygon2D& outer, const Polygon2D& hole, const std::vector<Polygon2D>& others) {
			const auto crosses = [](const Polygon2D& polygon, const glm::vec2& a, const glm::vec2& b) {
				for (size_t i = 0; i < polygon.size(); i++) {
					const glm::vec2 &c = polygon[i], &d = polygon[(i + 1) % polygon.size()];
					if (c == a || c == b || d == a || d == b) continue;
					if ((Cross(a, b, c) > 0.0f) != (Cross(a, b, d) > 0.0f) && (Cross(c, d, a) > 0.0f) != (Cross(c, d, b) > 0.0f)) return true;
				}
				return false;
			};
			std::vector<std::tuple<float, size_t, size_t>> ways;
			for (size_t h = 0; h < hole.size(); h++)
				for (size_t o = 0; o < outer.size(); o++) { const glm::vec2 d = hole[h] - outer[o]; ways.emplace_back(glm::dot(d, d), o, h); }
			std::sort(ways.begin(), ways.end());
			for (size_t w = 0; w < ways.size(); w++) {
				const auto [length, o, h] = ways[w];
				bool blocked = crosses(outer, outer[o], hole[h]) || crosses(hole, outer[o], hole[h]);
				for (size_t k = 0; k < others.size() && !blocked; k++) blocked = crosses(others[k], outer[o], hole[h]);
				if (blocked && w + 1 < ways.size()) continue;
				Polygon2D joined(outer.begin(), outer.begin() + o + 1);
				for (size_t k = 0; k <= hole.size(); k++) joined.push_back(hole[(h + k) % hole.size()]);
				joined.insert(joined.end(), outer.begin() + o, outer.end());
				outer = std::move(joined);
				return;
			}
		}

		// Ear clipping, counter-clockwise. Corners in the same place (the bridges to the holes) do not block an ear
		void Triangulate(const Polygon2D& p, std::vector<std::array<glm::vec2, 3>>& out) {
			std::vector<int> left(p.size());
			std::iota(left.begin(), left.end(), 0);
			while (left.size() > 3) {
				size_t best = left.size();
				for (int pass = 0; pass < 2 && best == left.size(); pass++) {
					for (size_t i = 0; i < left.size(); i++) {
						const glm::vec2 &a = p[left[(i + left.size() - 1) % left.size()]], &b = p[left[i]], &c = p[left[(i + 1) % left.size()]];
						const float turn = Cross(a, b, c);
						if (pass == 0 ? turn <= 0.0f : turn != 0.0f) continue;   // second pass: flat corners, which are no triangle
						bool ear = true;
						if (pass == 0)
							for (int k : left) {
								const glm::vec2& q = p[k];
								if (q == a || q == b || q == c) continue;
								if (Cross(a, b, q) >= 0.0f && Cross(b, c, q) >= 0.0f && Cross(c, a, q) >= 0.0f) { ear = false; break; }
							}
						if (ear) { best = i; break; }
					}
				}
				if (best == left.size()) return;   // it crosses itself: what is left is not filled
				const glm::vec2 &a = p[left[(best + left.size() - 1) % left.size()]], &b = p[left[best]], &c = p[left[(best + 1) % left.size()]];
				if (Cross(a, b, c) > 0.0f) out.push_back({ a, b, c });
				left.erase(left.begin() + best);
			}
			if (left.size() == 3 && Cross(p[left[0]], p[left[1]], p[left[2]]) > 0.0f) out.push_back({ p[left[0]], p[left[1]], p[left[2]] });
		}

		// The faces that close the mesh where the plane cuts it, looking along the normal of the plane
		std::vector<Polygon> Section(const Source& s, const Plane& plane, const glm::vec3& close, float reach) {
			// Every triangle it crosses gives a segment between two edges of the mesh, all of them the same way around
			struct Step { uint64_t To = 0; glm::vec3 At{ 0.0f }; bool Used = false; };
			std::unordered_multimap<uint64_t, Step> steps;
			const glm::vec3 absolute = glm::abs(plane.N);
			for (const Triangle& t : s.Triangles) {
				const glm::vec3 middle = (t.Min + t.Max) * 0.5f, half = (t.Max - t.Min) * 0.5f;
				if (std::abs(plane.Side(middle)) > glm::dot(absolute, half) + 1e-6f * s.Size) continue;
				float side[3];
				for (int k = 0; k < 3; k++) side[k] = plane.Side(s.Points[t.Point[k]]);
				uint64_t from = 0, to = 0;
				glm::vec3 at(0.0f);
				for (int k = 0; k < 3; k++) {
					const int a = t.Point[k], b = t.Point[(k + 1) % 3];
					const float da = side[k], db = side[(k + 1) % 3];
					if ((da <= 0.0f) == (db <= 0.0f)) continue;
					const uint64_t edge = (static_cast<uint64_t>(std::min(a, b)) << 32) | static_cast<uint32_t>(std::max(a, b));
					if (da > 0.0f) {   // back into what is kept: the cut face goes the other way than the surface, from here
						from = edge;
						// (the same way for both triangles of the edge: the same point)
						const bool turn = a > b;
						const glm::vec3 &pa = s.Points[turn ? b : a], &pb = s.Points[turn ? a : b];
						const float ta = turn ? db : da, tb = turn ? da : db;
						at = glm::mix(pa, pb, ta / (ta - tb));
					}
					else to = edge;
				}
				if (from && to) steps.emplace(from, Step{ to, at });
			}
			std::vector<Polygon> triangles;
			if (steps.empty()) return triangles;

			const glm::vec3 u = glm::normalize(std::abs(plane.N.x) < 0.9f ? glm::cross(glm::vec3(1, 0, 0), plane.N) : glm::cross(glm::vec3(0, 1, 0), plane.N));
			const glm::vec3 v = glm::cross(plane.N, u);
			const glm::vec3 origin = close - plane.N * plane.Side(close);
			const float tiny = s.Size * 1e-6f;
			std::vector<Polygon2D> outers, holes;
			for (auto& [start, first] : steps) {
				if (first.Used) continue;
				Polygon2D loop;
				uint64_t edge = start;
				for (;;) {
					auto [it, end] = steps.equal_range(edge);
					while (it != end && it->second.Used) ++it;
					if (it == end) break;   // back at the start, or a hole of the mesh: closed with a straight line
					it->second.Used = true;
					const glm::vec3 p = it->second.At - origin;
					const glm::vec2 q(glm::dot(p, u), glm::dot(p, v));
					if (loop.empty() || glm::distance(loop.back(), q) > tiny) loop.push_back(q);
					edge = it->second.To;
				}
				// Corners in a straight line only slow the rest
				for (size_t i = 0; loop.size() > 3 && i < loop.size();) {
					const glm::vec2 &a = loop[(i + loop.size() - 1) % loop.size()], &b = loop[i], &c = loop[(i + 1) % loop.size()];
					if (std::abs(Cross(a, b, c)) <= tiny * glm::distance(a, c)) loop.erase(loop.begin() + i);
					else i++;
				}
				if (loop.size() < 3) continue;
				const float area = AreaOf(loop);
				if (std::abs(area) < tiny * s.Size) continue;
				// What is far from the cell is not needed (its loop may be a long one)
				glm::vec2 lo(std::numeric_limits<float>::max()), hi(-lo);
				for (const glm::vec2& q : loop) { lo = glm::min(lo, q); hi = glm::max(hi, q); }
				if (lo.x > reach || lo.y > reach || hi.x < -reach || hi.y < -reach) continue;
				(area > 0.0f ? outers : holes).push_back(std::move(loop));
			}
			std::vector<std::vector<Polygon2D>> inside(outers.size());
			for (Polygon2D& hole : holes) {
				size_t owner = outers.size();
				float smallest = std::numeric_limits<float>::max();
				for (size_t o = 0; o < outers.size(); o++)
					if (const float area = AreaOf(outers[o]); area < smallest && Contains(outers[o], hole[0])) { smallest = area; owner = o; }
				if (owner < outers.size()) inside[owner].push_back(std::move(hole));
			}
			std::vector<std::array<glm::vec2, 3>> flat;
			for (size_t o = 0; o < outers.size(); o++) {
				for (const Polygon2D& hole : inside[o]) Bridge(outers[o], hole, inside[o]);
				Triangulate(outers[o], flat);
			}
			triangles.reserve(flat.size());
			for (const auto& t : flat) {
				Polygon polygon;
				for (const glm::vec2& q : t) polygon.push_back(origin + u * q.x + v * q.y);
				triangles.push_back(std::move(polygon));
			}
			return triangles;
		}

		// ---- A cell ----

		Cell MakeCell(const Source& s, const std::vector<glm::vec3>& sites, int index) {
			Cell cell;
			const glm::vec3 site = sites[index];
			std::vector<std::pair<float, int>> order;
			order.reserve(sites.size());
			for (int i = 0; i < static_cast<int>(sites.size()); i++)
				if (i != index) order.emplace_back(glm::distance(sites[i], site), i);
			std::sort(order.begin(), order.end());

			// The convex cell: a box around the mesh cut by the plane halfway to each of the others, near ones first
			struct Face { Plane On; int Other = -1; Polygon Corners; };
			std::vector<Face> faces;
			const glm::vec3 lo = s.Min - glm::vec3(s.Size * 0.05f), hi = s.Max + glm::vec3(s.Size * 0.05f);
			for (int axis = 0; axis < 3; axis++)
				for (int up = 0; up < 2; up++) {
					const int a = (axis + 1) % 3, b = (axis + 2) % 3;
					Face face;
					face.On.N[axis] = up ? 1.0f : -1.0f;
					face.On.D = up ? hi[axis] : -lo[axis];
					for (int k = 0; k < 4; k++) {
						glm::vec3 p;
						p[axis] = up ? hi[axis] : lo[axis];
						p[a] = (k == 1 || k == 2) ? hi[a] : lo[a];
						p[b] = k >= 2 ? hi[b] : lo[b];
						face.Corners.push_back(p);
					}
					faces.push_back(std::move(face));
				}
			Polygon scratch;
			const auto radius = [&] {
				float r = 0.0f;
				for (const Face& f : faces) for (const glm::vec3& p : f.Corners) r = std::max(r, glm::distance(p, site));
				return r;
			};
			float reach = radius();
			for (const auto& [distance, other] : order) {
				if (distance * 0.5f > reach) break;
				if (distance < s.Size * 1e-6f) continue;   // two in the same place: the cell is of both, the first one keeps it
				Plane plane;
				plane.N = (sites[other] - site) / distance;
				plane.D = glm::dot(plane.N, (sites[other] + site) * 0.5f);
				bool cut = false;
				std::vector<glm::vec3> rim;
				for (Face& face : faces) {
					bool crossed = false;
					for (const glm::vec3& p : face.Corners) crossed |= plane.Side(p) > 0.0f;
					if (!crossed) continue;
					cut = true;
					const size_t n = face.Corners.size();
					for (size_t i = 0; i < n; i++) {
						const glm::vec3 &a = face.Corners[i], &b = face.Corners[(i + 1) % n];
						const float da = plane.Side(a), db = plane.Side(b);
						if ((da <= 0.0f) != (db <= 0.0f)) rim.push_back(glm::mix(a, b, da / (da - db)));
					}
					Clip(face.Corners, plane, scratch);
				}
				if (!cut) continue;
				std::erase_if(faces, [](const Face& f) { return f.Corners.empty(); });
				if (rim.size() >= 3) {
					// The new face is convex: its corners by their angle
					glm::vec3 center(0.0f);
					for (const glm::vec3& p : rim) center += p;
					center /= static_cast<float>(rim.size());
					const glm::vec3 u = glm::normalize(std::abs(plane.N.x) < 0.9f ? glm::cross(glm::vec3(1, 0, 0), plane.N) : glm::cross(glm::vec3(0, 1, 0), plane.N));
					const glm::vec3 v = glm::cross(plane.N, u);
					const auto angle = [&](const glm::vec3& p) { return std::atan2(glm::dot(p - center, v), glm::dot(p - center, u)); };
					std::sort(rim.begin(), rim.end(), [&](const glm::vec3& a, const glm::vec3& b) { return angle(a) < angle(b); });
					faces.push_back({ plane, other, std::move(rim) });
				}
				reach = radius();
			}

			// Its part of the surface
			glm::vec3 cellMin(std::numeric_limits<float>::max()), cellMax(-cellMin);
			for (const Face& f : faces) for (const glm::vec3& p : f.Corners) { cellMin = glm::min(cellMin, p); cellMax = glm::max(cellMax, p); }
			std::vector<Vertex> polygon, scratchVertices;
			for (const Triangle& t : s.Triangles) {
				if (glm::any(glm::greaterThan(t.Min, cellMax)) || glm::any(glm::lessThan(t.Max, cellMin))) continue;
				const auto& vertices = (*s.Parts)[t.Part].Vertices;
				polygon.clear();
				for (int k = 0; k < 3; k++) { polygon.push_back(vertices[t.Corner[k]]); polygon.back().Position = s.Points[t.Point[k]]; }
				for (const Face& f : faces) {
					if (f.Other < 0) continue;
					Clip(polygon, f.On, scratchVertices);
					if (polygon.empty()) break;
				}
				if (!polygon.empty()) cell.Surface.push_back({ t.Part, polygon });
			}

			// And the faces where it was cut
			for (const Face& f : faces) {
				if (f.Other < 0) continue;
				cell.Neighbours.push_back(f.Other);
				if (f.Other < index) continue;
				glm::vec3 center(0.0f);
				for (const glm::vec3& p : f.Corners) center += p;
				center /= static_cast<float>(f.Corners.size());
				float wide = 0.0f;
				for (const glm::vec3& p : f.Corners) wide = std::max(wide, glm::distance(p, center));
				for (Polygon& triangle : Section(s, f.On, center, wide)) {
					for (const Face& other : faces) {
						if (&other == &f || other.Other < 0) continue;
						Clip(triangle, other.On, scratch);
						if (triangle.empty()) break;
					}
					if (!triangle.empty()) cell.Cuts.push_back({ f.Other, f.On.N, std::move(triangle) });
				}
			}
			return cell;
		}

		// ---- The pieces ----

		struct Union {
			std::vector<int> Parent;
			explicit Union(size_t n) : Parent(n) { std::iota(Parent.begin(), Parent.end(), 0); }
			int Of(int i) { while (Parent[i] != i) i = Parent[i] = Parent[Parent[i]]; return i; }
			void Join(int a, int b) { Parent[Of(a)] = Of(b); }
		};

		// Points closer than a hair are the same one, wherever the lines of its grid fall
		class PointGrid {
		public:
			PointGrid(const glm::vec3& origin, float tolerance) : m_Origin(origin), m_Tolerance(tolerance) {}
			int Add(const glm::vec3& p) {
				const glm::ivec3 c = glm::ivec3(glm::floor((p - m_Origin) / (m_Tolerance * 2.0f)));
				for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) for (int z = -1; z <= 1; z++) {
					const auto it = m_Cells.find(Key(c + glm::ivec3(x, y, z)));
					if (it == m_Cells.end()) continue;
					for (int i : it->second) if (glm::distance(Points[i], p) <= m_Tolerance) return i;
				}
				Points.push_back(p);
				m_Cells[Key(c)].push_back(static_cast<int>(Points.size()) - 1);
				return static_cast<int>(Points.size()) - 1;
			}
			std::vector<glm::vec3> Points;
		private:
			static uint64_t Key(const glm::ivec3& c) {
				return (static_cast<uint64_t>(static_cast<uint32_t>(c.x) & 0x1FFFFF) << 42) | (static_cast<uint64_t>(static_cast<uint32_t>(c.y) & 0x1FFFFF) << 21) | (static_cast<uint32_t>(c.z) & 0x1FFFFF);
			}
			glm::vec3 m_Origin;
			float m_Tolerance;
			std::unordered_map<uint64_t, std::vector<int>> m_Cells;
		};

		struct Face3D { int Part = 0; int Other = -1; int CutId = -1; glm::vec3 Normal{ 0.0f }; std::vector<Vertex> Corners; };

		void Finish(FracturePiece& piece, const std::vector<const Face3D*>& faces, int cutPart, const glm::vec3& around, float tolerance) {
			piece.Parts.resize(static_cast<size_t>(cutPart) + 1);
			PointGrid points(around, tolerance);
			double volume = 0.0;
			glm::dvec3 moment(0.0);
			piece.Min = glm::vec3(std::numeric_limits<float>::max());
			piece.Max = -piece.Min;
			for (const Face3D* face : faces) {
				FracturePart& part = piece.Parts[face->Part];
				const uint32_t first = static_cast<uint32_t>(part.Vertices.size());
				for (Vertex v : face->Corners) {
					const float length = glm::length(v.Normal);
					if (length > 1e-6f) v.Normal /= length;
					part.Vertices.push_back(v);
					points.Add(v.Position);
					piece.Min = glm::min(piece.Min, v.Position);
					piece.Max = glm::max(piece.Max, v.Position);
				}
				for (uint32_t k = 1; k + 1 < face->Corners.size(); k++) {
					part.Indices.insert(part.Indices.end(), { first, first + k, first + k + 1 });
					const glm::dvec3 a(face->Corners[0].Position - around), b(face->Corners[k].Position - around), c(face->Corners[k + 1].Position - around);
					const double tetrahedron = glm::dot(a, glm::cross(b, c)) / 6.0;
					volume += tetrahedron;
					moment += (a + b + c) * 0.25 * tetrahedron;
				}
			}
			piece.Points = std::move(points.Points);
			const glm::vec3 size = piece.Max - piece.Min;
			const float box = std::max(size.x * size.y * size.z, 1e-9f);
			const glm::vec3 center = volume > 1e-12 ? around + glm::vec3(moment / volume) : glm::vec3(0.0f);
			// (a mesh with holes has no volume to speak of)
			if (volume > box * 0.01 && glm::all(glm::greaterThanEqual(center, piece.Min)) && glm::all(glm::lessThanEqual(center, piece.Max))) {
				piece.Volume = static_cast<float>(volume);
				piece.Center = center;
			}
			else {
				piece.Volume = box * 0.3f;
				piece.Center = (piece.Min + piece.Max) * 0.5f;
			}
		}

		template<typename F>
		void ForEach(size_t count, F&& work) {
			if (JobSystem::IsInitialized() && count > 8) {
				auto counter = JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(count), [&](uint32_t i) { work(i); }, 4);
				JobSystem::Get().Wait(counter);
			}
			else for (size_t i = 0; i < count; i++) work(static_cast<uint32_t>(i));
		}
	}

	FractureResult Fracture(const std::vector<FracturePart>& given, const FractureSettings& settings, int mostPieces) {
		FractureResult result;
		// Splinters: the same cells in a space where its longest side is shorter
		glm::vec3 stretch(1.0f);
		std::vector<FracturePart> squeezed;
		if (settings.Shape == FractureSettings::Pattern::Splinters) {
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
			for (const auto& part : given) for (const Vertex& v : part.Vertices) { lo = glm::min(lo, v.Position); hi = glm::max(hi, v.Position); }
			const glm::vec3 size = hi - lo;
			const int longest = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
			stretch[longest] = 6.0f;
			squeezed = given;
			for (auto& part : squeezed) for (Vertex& v : part.Vertices) v.Position /= stretch;
		}
		const std::vector<FracturePart>& parts = squeezed.empty() ? given : squeezed;

		const Source source = Weld(parts);
		if (source.Triangles.empty()) return result;
		result.Closed = source.Closed;
		const int count = std::clamp(settings.Pieces, 1, std::max(mostPieces, 1));
		const std::vector<glm::vec3> sites = Sites(source, settings, count);
		std::vector<Cell> cells(sites.size());
		ForEach(cells.size(), [&](uint32_t i) { cells[i] = MakeCell(source, sites, static_cast<int>(i)); });

		// All the faces of every cell, those cut by both
		const int cutPart = static_cast<int>(parts.size());
		const float scale = 1.0f / std::max(settings.InsideScale, 0.01f);
		std::vector<std::vector<Face3D>> faces(cells.size());
		int cuts = 0;
		for (size_t c = 0; c < cells.size(); c++) {
			for (SurfacePolygon& polygon : cells[c].Surface) {
				Face3D face;
				face.Part = polygon.Part;
				face.Corners = std::move(polygon.Corners);
				for (Vertex& v : face.Corners) v.Position *= stretch;
				faces[c].push_back(std::move(face));
			}
			for (const Cut& cut : cells[c].Cuts) {
				Face3D face;
				face.Part = cutPart;
				face.CutId = cuts++;
				face.Normal = glm::normalize(cut.Normal / stretch);
				const glm::vec3 a = glm::abs(face.Normal);
				const int flat = a.x > a.y && a.x > a.z ? 0 : a.y > a.z ? 1 : 2;
				const int uAxis = flat == 0 ? 2 : 0, vAxis = flat == 1 ? 2 : 1;
				glm::vec3 tangent(0.0f), bitangent(0.0f);
				tangent[uAxis] = 1.0f;
				bitangent[vAxis] = 1.0f;
				tangent = glm::normalize(tangent - face.Normal * glm::dot(face.Normal, tangent));
				bitangent = glm::normalize(bitangent - face.Normal * glm::dot(face.Normal, bitangent) - tangent * glm::dot(tangent, bitangent));
				for (const glm::vec3& p : cut.Corners) {
					Vertex v{};
					v.Position = p * stretch;
					v.Normal = face.Normal;
					v.TexCoords = v.TexCoords1 = glm::vec2(v.Position[uAxis], v.Position[vAxis]) * scale;
					v.Tangent = tangent;
					v.Bitangent = bitangent;
					v.EntityID = -1;
					v.Color = glm::vec4(1.0f);
					face.Corners.push_back(v);
				}
				Face3D turned = face;
				std::reverse(turned.Corners.begin(), turned.Corners.end());
				turned.Normal = -face.Normal;
				for (Vertex& v : turned.Corners) v.Normal = turned.Normal;
				face.Other = cut.Other;
				turned.Other = static_cast<int>(c);
				faces[c].push_back(std::move(face));
				faces[cut.Other].push_back(std::move(turned));
			}
		}

		// A cell may hold two places of the mesh that do not touch (two legs of a chair): each one is a piece
		const float tolerance = source.Size * 2e-4f;
		std::vector<std::vector<std::vector<const Face3D*>>> groups(cells.size());
		ForEach(cells.size(), [&](uint32_t c) {
			if (faces[c].empty()) return;
			PointGrid grid(sites[c] * stretch, tolerance);
			std::vector<int> first(faces[c].size());
			std::vector<std::pair<int, int>> joins;
			for (size_t f = 0; f < faces[c].size(); f++)
				for (size_t k = 0; k < faces[c][f].Corners.size(); k++) {
					const int point = grid.Add(faces[c][f].Corners[k].Position);
					if (k == 0) first[f] = point;
					else joins.emplace_back(first[f], point);
				}
			Union together(grid.Points.size());
			for (const auto& [a, b] : joins) together.Join(a, b);
			std::map<int, std::vector<const Face3D*>> byGroup;
			for (size_t f = 0; f < faces[c].size(); f++) byGroup[together.Of(first[f])].push_back(&faces[c][f]);
			// Crumbs with no volume (a corner of the surface the cell only grazes) stay with its largest piece
			const auto volumeOf = [&](const std::vector<const Face3D*>& members) {
				double volume = 0.0;
				const glm::vec3 around = members[0]->Corners[0].Position;
				for (const Face3D* face : members)
					for (size_t k = 1; k + 1 < face->Corners.size(); k++)
						volume += glm::dot(face->Corners[0].Position - around, glm::cross(face->Corners[k].Position - around, face->Corners[k + 1].Position - around)) / 6.0f;
				return volume;
			};
			std::vector<std::pair<double, std::vector<const Face3D*>>> sorted;
			for (auto& [group, members] : byGroup) { const double volume = volumeOf(members); sorted.emplace_back(volume, std::move(members)); }
			std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
			for (auto& [volume, members] : sorted) {
				if (groups[c].empty() || volume > sorted[0].first * 1e-3) groups[c].push_back(std::move(members));
				else groups[c][0].insert(groups[c][0].end(), members.begin(), members.end());
			}
		});
		size_t total = 0;
		for (const auto& g : groups) total += g.size();
		if (total > static_cast<size_t>(mostPieces))   // too many: those cells stay in one
			for (auto& g : groups) {
				while (g.size() > 1 && total > static_cast<size_t>(mostPieces)) {
					g[0].insert(g[0].end(), g.back().begin(), g.back().end());
					g.pop_back();
					total--;
				}
			}

		std::vector<std::pair<int, int>> places;   // cell, group
		for (size_t c = 0; c < groups.size(); c++) for (size_t g = 0; g < groups[c].size(); g++) places.emplace_back(static_cast<int>(c), static_cast<int>(g));
		result.Pieces.resize(places.size());
		ForEach(places.size(), [&](uint32_t i) {
			const auto [c, g] = places[i];
			Finish(result.Pieces[i], groups[c][g], cutPart, sites[c] * stretch, tolerance);
		});

		// The two pieces of every cut face touch there
		std::vector<std::array<int, 2>> sides(cuts, { -1, -1 });
		std::vector<const Face3D*> faceOf(cuts, nullptr);
		for (size_t i = 0; i < places.size(); i++)
			for (const Face3D* face : groups[places[i].first][places[i].second])
				if (face->CutId >= 0) { auto& side = sides[face->CutId]; (side[0] < 0 ? side[0] : side[1]) = static_cast<int>(i); faceOf[face->CutId] = face; }
		std::map<std::pair<int, int>, FractureLink> links;
		for (int id = 0; id < cuts; id++) {
			const auto [a, b] = sides[id];
			if (a < 0 || b < 0 || a == b) continue;
			FractureLink& link = links[{ std::min(a, b), std::max(a, b) }];
			const auto& corners = faceOf[id]->Corners;
			for (size_t k = 1; k + 1 < corners.size(); k++) {
				const float area = 0.5f * glm::length(glm::cross(corners[k].Position - corners[0].Position, corners[k + 1].Position - corners[0].Position));
				link.Area += area;
				link.Center += (corners[0].Position + corners[k].Position + corners[k + 1].Position) / 3.0f * area;
			}
		}
		for (auto& [pair, link] : links) {
			if (link.Area <= tolerance * tolerance) continue;
			link.A = pair.first;
			link.B = pair.second;
			link.Center /= link.Area;
			result.Links.push_back(link);
		}
		return result;
	}

}
