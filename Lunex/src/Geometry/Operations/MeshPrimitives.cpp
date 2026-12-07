#include "stpch.h"
#include "MeshPrimitives.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <map>
#include <tuple>

namespace Lunex::Geo::MeshPrimitives {

	namespace {
		// Collects points, faces with their corner UVs and smooth flags
		class Builder {
		public:
			int Point(const glm::vec3& p) { return m_Mesh.AddPoint(p); }
			const glm::vec3& PositionOf(int point) const { return m_Mesh.Positions[point]; }
			void SetSmooth(bool smooth) { m_Smooth = smooth; }

			// A face and the UV of each corner. With `outsideOf`, turned so its normal points away
			// from that point (convex shapes around it)
			void Face(std::vector<int> points, std::vector<glm::vec2> uvs, const glm::vec3* outsideOf = nullptr) {
				if (outsideOf) {
					glm::vec3 n(0.0f), center(0.0f);
					for (size_t i = 0; i < points.size(); i++) {
						const glm::vec3& a = m_Mesh.Positions[points[i]];
						const glm::vec3& b = m_Mesh.Positions[points[(i + 1) % points.size()]];
						n += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
						center += a;
					}
					center /= static_cast<float>(points.size());
					if (glm::dot(n, center - *outsideOf) < 0.0f) {
						std::reverse(points.begin(), points.end());
						std::reverse(uvs.begin(), uvs.end());
					}
				}
				m_Mesh.AddFace(points.data(), points.size());
				for (const glm::vec2& uv : uvs) m_UVs.emplace_back(uv, 0.0f);
				m_FaceSmooth.push_back(m_Smooth ? 1 : 0);
			}

			GeoMesh Finish() {
				if (m_Mesh.CornerCount() > 0) m_Mesh.CornerAttributes.Set("uv_map", std::move(m_UVs));
				if (std::any_of(m_FaceSmooth.begin(), m_FaceSmooth.end(), [](uint8_t s) { return s != 0; }))
					m_Mesh.FaceAttributes.Set("smooth", std::move(m_FaceSmooth));
				m_Mesh.SyncAttributeSizes();
				return std::move(m_Mesh);
			}

		private:
			GeoMesh m_Mesh;
			std::vector<glm::vec3> m_UVs;
			std::vector<uint8_t> m_FaceSmooth;
			bool m_Smooth = false;
		};

		const glm::vec3 kOrigin(0.0f);
		const glm::vec3 kBelow(0.0f, -1.0f, 0.0f);   // reference that turns flat XZ faces up

		// Coordinate `i` of `n` along a side of `size`, centered; the ends exactly +-size/2, so
		// faces that meet compute the same points
		float Along(int i, int n, float size) {
			if (i == n - 1) return size * 0.5f;
			if (i == 0) return -size * 0.5f;
			return -size * 0.5f + size * static_cast<float>(i) / static_cast<float>(n - 1);
		}
	}

	GeoMesh Grid(float sizeX, float sizeZ, int vx, int vz) {
		vx = std::max(vx, 2);
		vz = std::max(vz, 2);
		Builder b;
		for (int iz = 0; iz < vz; iz++)
			for (int ix = 0; ix < vx; ix++)
				b.Point({ Along(ix, vx, sizeX), 0.0f, -Along(iz, vz, sizeZ) });   // rows go towards -Z: v up seen from above
		auto uv = [&](int ix, int iz) { return glm::vec2(static_cast<float>(ix) / (vx - 1), static_cast<float>(iz) / (vz - 1)); };
		for (int iz = 0; iz + 1 < vz; iz++)
			for (int ix = 0; ix + 1 < vx; ix++) {
				const int a = iz * vx + ix;
				b.Face({ a, a + 1, a + 1 + vx, a + vx }, { uv(ix, iz), uv(ix + 1, iz), uv(ix + 1, iz + 1), uv(ix, iz + 1) }, &kBelow);
			}
		return b.Finish();
	}

	GeoMesh Cube(const glm::vec3& size, int vx, int vy, int vz) {
		const int counts[3] = { std::max(vx, 2), std::max(vy, 2), std::max(vz, 2) };
		Builder b;
		std::map<std::tuple<float, float, float>, int> welded;
		auto point = [&](const glm::vec3& p) {
			auto [it, added] = welded.try_emplace({ p.x, p.y, p.z }, 0);
			if (added) it->second = b.Point(p);
			return it->second;
		};
		// Each side: its normal axis and the two axes across it
		for (int axis = 0; axis < 3; axis++) {
			const int u = (axis + 1) % 3, v = (axis + 2) % 3;
			for (int side = 0; side < 2; side++) {
				const int nu = counts[u], nv = counts[v];
				std::vector<int> grid(static_cast<size_t>(nu) * nv);
				for (int j = 0; j < nv; j++)
					for (int i = 0; i < nu; i++) {
						glm::vec3 p;
						p[axis] = (side == 0 ? -0.5f : 0.5f) * size[axis];
						p[u] = Along(i, nu, size[u]);
						p[v] = Along(j, nv, size[v]);
						grid[j * nu + i] = point(p);
					}
				auto uv = [&](int i, int j) {
					// Mirrored on the negative side so the texture reads the right way seen from outside
					const float s = static_cast<float>(i) / (nu - 1);
					return glm::vec2(side == 0 ? 1.0f - s : s, static_cast<float>(j) / (nv - 1));
				};
				for (int j = 0; j + 1 < nv; j++)
					for (int i = 0; i + 1 < nu; i++)
						b.Face({ grid[j * nu + i], grid[j * nu + i + 1], grid[(j + 1) * nu + i + 1], grid[(j + 1) * nu + i] },
							{ uv(i, j), uv(i + 1, j), uv(i + 1, j + 1), uv(i, j + 1) }, &kOrigin);
			}
		}
		return b.Finish();
	}

	GeoMesh UVSphere(float radius, int segments, int rings) {
		segments = std::max(segments, 3);
		rings = std::max(rings, 2);
		Builder b;
		b.SetSmooth(true);
		const int top = b.Point({ 0.0f, radius, 0.0f });
		std::vector<int> ring((rings - 1) * segments);
		for (int k = 1; k < rings; k++) {
			const float theta = glm::pi<float>() * k / rings;
			const float y = radius * std::cos(theta), r = radius * std::sin(theta);
			for (int s = 0; s < segments; s++) {
				const float phi = glm::two_pi<float>() * s / segments;
				ring[(k - 1) * segments + s] = b.Point({ r * std::cos(phi), y, -r * std::sin(phi) });
			}
		}
		const int bottom = b.Point({ 0.0f, -radius, 0.0f });
		auto at = [&](int k, int s) { return ring[(k - 1) * segments + (s % segments)]; };
		auto uv = [&](float s, float k) { return glm::vec2(s / segments, 1.0f - k / rings); };
		for (int s = 0; s < segments; s++) {
			b.Face({ top, at(1, s), at(1, s + 1) }, { uv(s + 0.5f, 0.0f), uv(float(s), 1.0f), uv(s + 1.0f, 1.0f) }, &kOrigin);
			for (int k = 1; k + 1 < rings; k++)
				b.Face({ at(k, s), at(k + 1, s), at(k + 1, s + 1), at(k, s + 1) },
					{ uv(float(s), float(k)), uv(float(s), k + 1.0f), uv(s + 1.0f, k + 1.0f), uv(s + 1.0f, float(k)) }, &kOrigin);
			b.Face({ bottom, at(rings - 1, s + 1), at(rings - 1, s) }, { uv(s + 0.5f, float(rings)), uv(s + 1.0f, rings - 1.0f), uv(float(s), rings - 1.0f) }, &kOrigin);
		}
		return b.Finish();
	}

	GeoMesh IcoSphere(float radius, int subdivisions) {
		subdivisions = std::clamp(subdivisions, 1, 8);
		const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
		std::vector<glm::vec3> points = {
			{ -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t },
			{ 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
		std::vector<glm::ivec3> faces = {
			{ 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
			{ 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
		for (glm::vec3& p : points) p = glm::normalize(p);
		for (int level = 1; level < subdivisions; level++) {
			std::map<std::pair<int, int>, int> middle;
			auto mid = [&](int a, int c) {
				const auto key = std::minmax(a, c);
				auto [it, added] = middle.try_emplace(key, 0);
				if (added) { it->second = static_cast<int>(points.size()); points.push_back(glm::normalize(points[a] + points[c])); }
				return it->second;
			};
			std::vector<glm::ivec3> next;
			next.reserve(faces.size() * 4);
			for (const glm::ivec3& f : faces) {
				const int ab = mid(f.x, f.y), bc = mid(f.y, f.z), ca = mid(f.z, f.x);
				next.push_back({ f.x, ab, ca }); next.push_back({ f.y, bc, ab }); next.push_back({ f.z, ca, bc }); next.push_back({ ab, bc, ca });
			}
			faces = std::move(next);
		}
		Builder b;
		b.SetSmooth(true);
		for (const glm::vec3& p : points) b.Point(p * radius);
		auto spherical = [](const glm::vec3& p) {
			return glm::vec2(0.5f + std::atan2(-p.z, p.x) / glm::two_pi<float>(), 0.5f + std::asin(std::clamp(p.y, -1.0f, 1.0f)) / glm::pi<float>());
		};
		for (const glm::ivec3& f : faces) {
			glm::vec2 uv[3] = { spherical(points[f.x]), spherical(points[f.y]), spherical(points[f.z]) };
			// Across the seam: bring the corners to the same side
			const float maxU = std::max({ uv[0].x, uv[1].x, uv[2].x });
			for (glm::vec2& c : uv) if (maxU - c.x > 0.5f) c.x += 1.0f;
			// At a pole the longitude is undefined: use the others'
			const int ids[3] = { f.x, f.y, f.z };
			for (int i = 0; i < 3; i++)
				if (std::abs(points[ids[i]].y) > 0.9999f) uv[i].x = (uv[(i + 1) % 3].x + uv[(i + 2) % 3].x) * 0.5f;
			b.Face({ f.x, f.y, f.z }, { uv[0], uv[1], uv[2] }, &kOrigin);
		}
		return b.Finish();
	}

	GeoMesh Cone(int vertices, int sideSegments, float radiusTop, float radiusBottom, float depth, Fill fill) {
		vertices = std::max(vertices, 3);
		sideSegments = std::max(sideSegments, 1);
		Builder b;
		// Rings from the top down; a ring of radius zero at an end is a single point (apex)
		std::vector<std::vector<int>> rings;
		for (int j = 0; j <= sideSegments; j++) {
			const float t = static_cast<float>(j) / sideSegments;
			const float y = j == sideSegments ? -depth * 0.5f : depth * 0.5f - depth * t;
			const float r = radiusTop + (radiusBottom - radiusTop) * t;
			std::vector<int> ring;
			if (r == 0.0f && (j == 0 || j == sideSegments)) ring.push_back(b.Point({ 0.0f, y, 0.0f }));
			else for (int s = 0; s < vertices; s++) {
				const float phi = glm::two_pi<float>() * s / vertices;
				ring.push_back(b.Point({ r * std::cos(phi), y, -r * std::sin(phi) }));
			}
			rings.push_back(std::move(ring));
		}
		// Side: the upper half of the UV square; caps: circles in the lower half
		auto sideUV = [&](float s, int j) { return glm::vec2(s / vertices, 1.0f - 0.5f * static_cast<float>(j) / sideSegments); };
		b.SetSmooth(true);
		for (int j = 0; j < sideSegments; j++) {
			const auto& upper = rings[j];
			const auto& lower = rings[j + 1];
			for (int s = 0; s < vertices; s++) {
				const int s1 = (s + 1) % vertices;
				const glm::vec3 axisPoint(0.0f, b.PositionOf(upper[0]).y * 0.5f + b.PositionOf(lower[0]).y * 0.5f, 0.0f);
				if (upper.size() == 1)
					b.Face({ upper[0], lower[s], lower[s1] }, { sideUV(s + 0.5f, j), sideUV(float(s), j + 1), sideUV(s + 1.0f, j + 1) }, &axisPoint);
				else if (lower.size() == 1)
					b.Face({ upper[s], lower[0], upper[s1] }, { sideUV(float(s), j), sideUV(s + 0.5f, j + 1), sideUV(s + 1.0f, j) }, &axisPoint);
				else
					b.Face({ upper[s], lower[s], lower[s1], upper[s1] }, { sideUV(float(s), j), sideUV(float(s), j + 1), sideUV(s + 1.0f, j + 1), sideUV(s + 1.0f, j) }, &axisPoint);
			}
		}
		b.SetSmooth(false);
		if (fill != Fill::None) {
			for (int end = 0; end < 2; end++) {
				const auto& ring = end == 0 ? rings.front() : rings.back();
				if (ring.size() < 3) continue;
				const glm::vec2 center(end == 0 ? 0.25f : 0.75f, 0.25f);
				auto capUV = [&](int s) {
					const float phi = glm::two_pi<float>() * s / vertices;
					return center + 0.25f * glm::vec2(std::cos(phi), end == 0 ? std::sin(phi) : -std::sin(phi));
				};
				const float y = b.PositionOf(ring[0]).y;
				const glm::vec3 inside(0.0f, end == 0 ? y - 1.0f : y + 1.0f, 0.0f);
				if (fill == Fill::NGon) {
					std::vector<glm::vec2> uvs;
					for (int s = 0; s < vertices; s++) uvs.push_back(capUV(s));
					b.Face(ring, uvs, &inside);
				}
				else {
					const int c = b.Point({ 0.0f, y, 0.0f });
					for (int s = 0; s < vertices; s++)
						b.Face({ c, ring[s], ring[(s + 1) % vertices] }, { center, capUV(s), capUV(s + 1) }, &inside);
				}
			}
		}
		return b.Finish();
	}

	GeoMesh Circle(int vertices, float radius, Fill fill) {
		vertices = std::max(vertices, 3);
		Builder b;
		std::vector<int> ring;
		std::vector<glm::vec2> uvs;
		for (int s = 0; s < vertices; s++) {
			const float phi = glm::two_pi<float>() * s / vertices;
			ring.push_back(b.Point({ radius * std::cos(phi), 0.0f, -radius * std::sin(phi) }));
			uvs.push_back(glm::vec2(0.5f) + 0.5f * glm::vec2(std::cos(phi), std::sin(phi)));
		}
		if (fill == Fill::NGon) b.Face(ring, uvs, &kBelow);
		else if (fill == Fill::TriangleFan) {
			const int c = b.Point(glm::vec3(0.0f));
			for (int s = 0; s < vertices; s++) b.Face({ c, ring[s], ring[(s + 1) % vertices] }, { glm::vec2(0.5f), uvs[s], uvs[(s + 1) % vertices] }, &kBelow);
		}
		return b.Finish();
	}

	GeoMesh Line(int count, const glm::vec3& start, const glm::vec3& offset) {
		Builder b;
		for (int i = 0; i < std::max(count, 0); i++) b.Point(start + offset * static_cast<float>(i));
		return b.Finish();
	}

}
