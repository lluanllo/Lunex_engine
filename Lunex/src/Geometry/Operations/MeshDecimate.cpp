#include "stpch.h"
#include "MeshOperations.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <queue>
#include <set>

namespace Lunex::Geo::MeshOperations {

	namespace {
		// Sum of squared distances to a set of planes (Garland & Heckbert, "Surface Simplification
		// Using Quadric Error Metrics", 1997): the upper triangle of a symmetric 4x4 matrix
		struct Quadric {
			std::array<double, 10> M{};

			static Quadric Plane(const glm::dvec3& n, double d, double weight) {
				Quadric q;
				const double v[4] = { n.x, n.y, n.z, d };
				int k = 0;
				for (int i = 0; i < 4; i++)
					for (int j = i; j < 4; j++) q.M[k++] = v[i] * v[j] * weight;
				return q;
			}
			Quadric& operator+=(const Quadric& o) { for (int i = 0; i < 10; i++) M[i] += o.M[i]; return *this; }
			Quadric operator+(const Quadric& o) const { Quadric q = *this; q += o; return q; }

			double Error(const glm::dvec3& p) const {
				const double x = p.x, y = p.y, z = p.z;
				return M[0] * x * x + 2 * M[1] * x * y + 2 * M[2] * x * z + 2 * M[3] * x
					+ M[4] * y * y + 2 * M[5] * y * z + 2 * M[6] * y
					+ M[7] * z * z + 2 * M[8] * z + M[9];
			}
			// The point of least error, when there is a single one
			bool Optimal(glm::dvec3& out) const {
				const glm::dmat3 a(M[0], M[1], M[2], M[1], M[4], M[5], M[2], M[5], M[7]);
				const double det = glm::determinant(a);
				if (std::abs(det) < 1e-12) return false;
				out = glm::inverse(a) * -glm::dvec3(M[3], M[6], M[8]);
				return true;
			}
		};

		struct Triangle {
			std::array<int, 3> Points;    // current points (after collapses)
			std::array<int, 3> Corners;   // corners of the triangulated mesh they came from
			int Face = 0;                 // face of the triangulated mesh
			bool Alive = true;
		};

		struct Candidate {
			double Cost;
			int A, B;
			uint32_t VersionA, VersionB;
			glm::dvec3 Target;
			bool operator<(const Candidate& o) const { return Cost > o.Cost; }   // least cost on top
		};

		glm::dvec3 Normal(const glm::dvec3& a, const glm::dvec3& b, const glm::dvec3& c) {
			const glm::dvec3 n = glm::cross(b - a, c - a);
			const double l = glm::length(n);
			return l > 0.0 ? n / l : glm::dvec3(0.0);
		}

		class Decimator {
		public:
			explicit Decimator(const GeoMesh& mesh) : m_Mesh(mesh) {
				m_Positions.reserve(mesh.PointCount());
				for (const glm::vec3& p : mesh.Positions) m_Positions.emplace_back(p);
				m_Quadrics.resize(mesh.PointCount());
				m_PointTriangles.resize(mesh.PointCount());
				m_Versions.assign(mesh.PointCount(), 0);
				for (size_t f = 0; f < mesh.FaceCount(); f++) {
					const int start = mesh.FaceStart(f);
					Triangle t;
					for (int i = 0; i < 3; i++) { t.Corners[i] = start + i; t.Points[i] = mesh.CornerPoints[start + i]; }
					t.Face = static_cast<int>(f);
					if (t.Points[0] == t.Points[1] || t.Points[1] == t.Points[2] || t.Points[0] == t.Points[2]) continue;
					for (int p : t.Points) m_PointTriangles[p].push_back(static_cast<int>(m_Triangles.size()));
					m_Triangles.push_back(t);
				}
				m_Alive = m_Triangles.size();
				BuildQuadrics();
			}

			GeoMesh Run(size_t targetTriangles) {
				for (size_t t = 0; t < m_Triangles.size(); t++)
					for (int i = 0; i < 3; i++) {
						const int a = m_Triangles[t].Points[i], b = m_Triangles[t].Points[(i + 1) % 3];
						if (a < b) Push(a, b);
					}
				while (m_Alive > targetTriangles && !m_Queue.empty()) {
					const Candidate c = m_Queue.top();
					m_Queue.pop();
					if (c.VersionA != m_Versions[c.A] || c.VersionB != m_Versions[c.B]) continue;   // outdated
					if (!std::isfinite(c.Cost)) break;
					Collapse(c.A, c.B, c.Target);
				}
				return Output();
			}

		private:
			void BuildQuadrics() {
				// Every face's plane, weighted by its area; borders get a steep plane along them so the
				// outline of the mesh keeps its shape
				std::map<std::pair<int, int>, std::pair<int, int>> edges;   // edge -> (uses, a triangle)
				for (size_t t = 0; t < m_Triangles.size(); t++) {
					const Triangle& tri = m_Triangles[t];
					const glm::dvec3 a = m_Positions[tri.Points[0]], b = m_Positions[tri.Points[1]], c = m_Positions[tri.Points[2]];
					const glm::dvec3 cross = glm::cross(b - a, c - a);
					const double area = glm::length(cross) * 0.5;
					if (area <= 0.0) continue;
					const glm::dvec3 n = cross / (area * 2.0);
					const Quadric q = Quadric::Plane(n, -glm::dot(n, a), area);
					for (int p : tri.Points) m_Quadrics[p] += q;
					for (int i = 0; i < 3; i++) {
						auto key = std::minmax(tri.Points[i], tri.Points[(i + 1) % 3]);
						auto& e = edges[{ key.first, key.second }];
						e.first++;
						e.second = static_cast<int>(t);
					}
				}
				for (const auto& [edge, use] : edges) {
					if (use.first != 1) continue;
					const Triangle& tri = m_Triangles[use.second];
					const glm::dvec3 a = m_Positions[edge.first], b = m_Positions[edge.second];
					const glm::dvec3 faceNormal = Normal(m_Positions[tri.Points[0]], m_Positions[tri.Points[1]], m_Positions[tri.Points[2]]);
					const glm::dvec3 along = b - a;
					const glm::dvec3 n = glm::cross(along, faceNormal);
					const double l = glm::length(n);
					if (l <= 0.0) continue;
					const Quadric q = Quadric::Plane(n / l, -glm::dot(n / l, a), glm::dot(along, along) * 1000.0);
					m_Quadrics[edge.first] += q;
					m_Quadrics[edge.second] += q;
				}
			}

			void Push(int a, int b) {
				const Quadric q = m_Quadrics[a] + m_Quadrics[b];
				const glm::dvec3 pa = m_Positions[a], pb = m_Positions[b], mid = (pa + pb) * 0.5;
				glm::dvec3 best = mid;
				double cost = q.Error(mid);
				glm::dvec3 optimal;
				// The optimal point only when it stays near the edge (flat areas have no single one)
				if (q.Optimal(optimal) && glm::length(optimal - mid) <= glm::length(pb - pa)) {
					const double e = q.Error(optimal);
					if (e < cost) { cost = e; best = optimal; }
				}
				for (const glm::dvec3& p : { pa, pb }) {
					const double e = q.Error(p);
					if (e < cost) { cost = e; best = p; }
				}
				if (Flips(a, b, best) || Flips(b, a, best)) cost = std::numeric_limits<double>::infinity();
				m_Queue.push({ std::max(cost, 0.0), a, b, m_Versions[a], m_Versions[b], best });
			}

			// Moving `from` to `target` turns a triangle around (or makes a sliver)
			bool Flips(int from, int other, const glm::dvec3& target) const {
				for (int t : m_PointTriangles[from]) {
					const Triangle& tri = m_Triangles[t];
					if (!tri.Alive) continue;
					if (std::find(tri.Points.begin(), tri.Points.end(), other) != tri.Points.end()) continue;   // goes away
					std::array<glm::dvec3, 3> before, after;
					for (int i = 0; i < 3; i++) {
						before[i] = m_Positions[tri.Points[i]];
						after[i] = tri.Points[i] == from ? target : before[i];
					}
					const glm::dvec3 n0 = Normal(before[0], before[1], before[2]), n1 = Normal(after[0], after[1], after[2]);
					if (glm::dot(n0, n1) < 0.2) return true;
				}
				return false;
			}

			// `b` goes into `a`, which moves to `target`
			void Collapse(int a, int b, const glm::dvec3& target) {
				m_Positions[a] = target;
				m_Quadrics[a] += m_Quadrics[b];
				for (int t : m_PointTriangles[b]) {
					Triangle& tri = m_Triangles[t];
					if (!tri.Alive) continue;
					if (std::find(tri.Points.begin(), tri.Points.end(), a) != tri.Points.end()) {
						tri.Alive = false;
						m_Alive--;
						continue;
					}
					for (int& p : tri.Points) if (p == b) p = a;
					m_PointTriangles[a].push_back(t);
				}
				m_PointTriangles[b].clear();
				m_Versions[a]++;
				m_Versions[b]++;
				// The edges around `a` cost something else now
				std::vector<int> around;
				auto& list = m_PointTriangles[a];
				list.erase(std::remove_if(list.begin(), list.end(), [&](int t) { return !m_Triangles[t].Alive; }), list.end());
				for (int t : list)
					for (int p : m_Triangles[t].Points)
						if (p != a && std::find(around.begin(), around.end(), p) == around.end()) around.push_back(p);
				for (int p : around) m_Versions[p]++;
				std::set<std::pair<int, int>> edges;
				for (int p : around)
					for (int t : m_PointTriangles[p]) {
						if (!m_Triangles[t].Alive) continue;
						for (int q : m_Triangles[t].Points) if (q != p) edges.insert(std::minmax(p, q));
					}
				for (const auto& [x, y] : edges) Push(x, y);
			}

			GeoMesh Output() const {
				GeoMesh out;
				out.Materials = m_Mesh.Materials;
				out.Positions.reserve(m_Positions.size());
				for (const glm::dvec3& p : m_Positions) out.Positions.emplace_back(p);
				out.PointAttributes = m_Mesh.PointAttributes;
				std::vector<int> faces, corners;
				for (const Triangle& t : m_Triangles) {
					if (!t.Alive) continue;
					for (int i = 0; i < 3; i++) { out.CornerPoints.push_back(t.Points[i]); corners.push_back(t.Corners[i]); }
					out.FaceOffsets.push_back(static_cast<int>(out.CornerPoints.size()));
					faces.push_back(t.Face);
				}
				out.FaceAttributes = m_Mesh.FaceAttributes.Gather(faces);
				out.CornerAttributes = m_Mesh.CornerAttributes.Gather(corners);
				// The points that went into others
				Mask unused(out.PointCount(), 1);
				for (int p : out.CornerPoints) unused[p] = 0;
				return DeletePoints(out, unused);
			}

			const GeoMesh& m_Mesh;
			std::vector<glm::dvec3> m_Positions;
			std::vector<Quadric> m_Quadrics;
			std::vector<Triangle> m_Triangles;
			std::vector<std::vector<int>> m_PointTriangles;
			std::vector<uint32_t> m_Versions;
			std::priority_queue<Candidate> m_Queue;
			size_t m_Alive = 0;
		};
	}

	GeoMesh Decimate(const GeoMesh& mesh, float ratio) {
		ratio = std::clamp(ratio, 0.0f, 1.0f);
		const GeoMesh triangles = Triangulate(mesh, Mask(mesh.FaceCount(), 1));
		if (ratio >= 1.0f || triangles.FaceCount() < 4) return triangles;
		const size_t target = std::max<size_t>(static_cast<size_t>(std::llround(triangles.FaceCount() * static_cast<double>(ratio))), 1);
		return Decimator(triangles).Run(target);
	}

}
