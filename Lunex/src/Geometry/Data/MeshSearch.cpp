#include "stpch.h"
#include "MeshSearch.h"

#include "GeoMath.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Lunex::Geo {

	namespace {
		constexpr uint32_t kLeaf = 4;
		constexpr int kMaxDepth = 64;

		// Weights of the point of a triangle closest to `p` (Ericson, Real-Time Collision Detection, 5.1.5)
		glm::vec3 ClosestWeights(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
			const glm::vec3 ab = b - a, ac = c - a, ap = p - a;
			const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
			if (d1 <= 0.0f && d2 <= 0.0f) return { 1.0f, 0.0f, 0.0f };
			const glm::vec3 bp = p - b;
			const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
			if (d3 >= 0.0f && d4 <= d3) return { 0.0f, 1.0f, 0.0f };
			const float vc = d1 * d4 - d3 * d2;
			if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) { const float v = d1 / (d1 - d3); return { 1.0f - v, v, 0.0f }; }
			const glm::vec3 cp = p - c;
			const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
			if (d6 >= 0.0f && d5 <= d6) return { 0.0f, 0.0f, 1.0f };
			const float vb = d5 * d2 - d1 * d6;
			if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) { const float w = d2 / (d2 - d6); return { 1.0f - w, 0.0f, w }; }
			const float va = d3 * d6 - d5 * d4;
			if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) { const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); return { 0.0f, 1.0f - w, w }; }
			const float sum = va + vb + vc;
			if (!(sum > 0.0f)) return { 1.0f, 0.0f, 0.0f };   // (a triangle with no area)
			return { va / sum, vb / sum, vc / sum };
		}

		// Where the ray enters the box, or infinity
		float Enter(const glm::vec3& mn, const glm::vec3& mx, const glm::vec3& origin, const glm::vec3& inverse, float most) {
			const glm::vec3 t0 = (mn - origin) * inverse, t1 = (mx - origin) * inverse;
			const glm::vec3 lo = glm::min(t0, t1), hi = glm::max(t0, t1);
			const float in = std::max({ lo.x, lo.y, lo.z, 0.0f }), out = std::min({ hi.x, hi.y, hi.z, most });
			return in <= out ? in : std::numeric_limits<float>::infinity();
		}

		float DistanceSquared(const glm::vec3& mn, const glm::vec3& mx, const glm::vec3& p) {
			const glm::vec3 d = glm::max(glm::max(mn - p, p - mx), glm::vec3(0.0f));
			return glm::dot(d, d);
		}
	}

	MeshSearch::MeshSearch(const GeoMesh& mesh) : m_Points(mesh.Positions) {
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			const int* corner = mesh.CornerPoints.data() + mesh.FaceStart(f);
			const int size = mesh.FaceSize(f), face = static_cast<int>(f);
			if (size <= 4) {
				for (int i = 2; i < size; i++) m_Triangles.push_back({ corner[0], corner[i - 1], corner[i], face });
				continue;
			}
			std::vector<glm::vec3> polygon(size);
			for (int i = 0; i < size; i++) polygon[i] = m_Points[corner[i]];
			for (const auto& t : GeoMath::TriangulatePolygon(polygon)) m_Triangles.push_back({ corner[t[0]], corner[t[1]], corner[t[2]], face });
		}
		if (m_Triangles.empty()) return;
		std::vector<glm::vec3> centers(m_Triangles.size());
		for (size_t i = 0; i < m_Triangles.size(); i++)
			centers[i] = (m_Points[m_Triangles[i].A] + m_Points[m_Triangles[i].B] + m_Points[m_Triangles[i].C]) / 3.0f;
		// The triangles are put in order through their indices, so that the centers go along
		std::vector<Triangle> given = m_Triangles;
		for (size_t i = 0; i < m_Triangles.size(); i++) m_Triangles[i].Face = static_cast<int>(i);
		m_Boxes.reserve(m_Triangles.size());
		m_Boxes.emplace_back();
		Split(0, 0, static_cast<uint32_t>(m_Triangles.size()), centers);
		for (Triangle& t : m_Triangles) t = given[t.Face];
	}

	void MeshSearch::Split(uint32_t box, uint32_t first, uint32_t count, const std::vector<glm::vec3>& centers) {
		glm::vec3 mn(std::numeric_limits<float>::max()), mx(-std::numeric_limits<float>::max()), cmn = mn, cmx = mx;
		for (uint32_t i = first; i < first + count; i++) {
			const Triangle& t = m_Triangles[i];
			for (const int p : { t.A, t.B, t.C }) { mn = glm::min(mn, m_Points[p]); mx = glm::max(mx, m_Points[p]); }
			cmn = glm::min(cmn, centers[t.Face]);
			cmx = glm::max(cmx, centers[t.Face]);
		}
		m_Boxes[box] = { mn, mx, first, count };
		if (count <= kLeaf) return;
		const glm::vec3 size = cmx - cmn;
		const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
		if (!(size[axis] > 0.0f)) return;   // (all in the same place)
		const uint32_t half = count / 2;
		std::nth_element(m_Triangles.begin() + first, m_Triangles.begin() + first + half, m_Triangles.begin() + first + count,
			[&](const Triangle& a, const Triangle& b) { return centers[a.Face][axis] < centers[b.Face][axis]; });
		const uint32_t left = static_cast<uint32_t>(m_Boxes.size());
		m_Boxes.emplace_back();
		m_Boxes.emplace_back();
		m_Boxes[box].First = left;
		m_Boxes[box].Count = 0;
		Split(left, first, half, centers);
		Split(left + 1, first + half, count - half, centers);
	}

	MeshSearch::Hit MeshSearch::At(const Triangle& t, const glm::vec3& weights, float distance) const {
		const glm::vec3 &a = m_Points[t.A], &b = m_Points[t.B], &c = m_Points[t.C];
		const glm::vec3 normal = glm::cross(b - a, c - a);
		const float length = glm::length(normal);
		Hit hit;
		hit.Found = true;
		hit.Position = a * weights.x + b * weights.y + c * weights.z;
		if (length > 0.0f) hit.Normal = normal / length;
		hit.Distance = distance;
		hit.Face = t.Face;
		hit.Points[0] = t.A; hit.Points[1] = t.B; hit.Points[2] = t.C;
		hit.Weights = weights;
		return hit;
	}

	MeshSearch::Hit MeshSearch::Raycast(const glm::vec3& origin, const glm::vec3& direction, float most) const {
		const float length = glm::length(direction);
		if (m_Boxes.empty() || !(length > 0.0f)) return {};
		const glm::vec3 way = direction / length;
		glm::vec3 inverse;
		for (int i = 0; i < 3; i++) inverse[i] = 1.0f / (std::abs(way[i]) > 1e-12f ? way[i] : std::copysign(1e-12f, way[i]));

		const Triangle* best = nullptr;
		glm::vec3 weights(0.0f);
		uint32_t stack[kMaxDepth];
		int top = 0;
		stack[top++] = 0;
		while (top > 0) {
			const Box& box = m_Boxes[stack[--top]];
			if (std::isinf(Enter(box.Min, box.Max, origin, inverse, most))) continue;
			if (box.Count == 0) {
				// (the closer half is looked at first: it often rules the other one out)
				const float l = Enter(m_Boxes[box.First].Min, m_Boxes[box.First].Max, origin, inverse, most);
				const float r = Enter(m_Boxes[box.First + 1].Min, m_Boxes[box.First + 1].Max, origin, inverse, most);
				stack[top++] = l <= r ? box.First + 1 : box.First;
				stack[top++] = l <= r ? box.First : box.First + 1;
				continue;
			}
			for (uint32_t i = box.First; i < box.First + box.Count; i++) {
				const Triangle& t = m_Triangles[i];
				const glm::vec3 ab = m_Points[t.B] - m_Points[t.A], ac = m_Points[t.C] - m_Points[t.A];
				const glm::vec3 p = glm::cross(way, ac);
				const float det = glm::dot(ab, p);
				if (det == 0.0f) continue;
				const glm::vec3 s = origin - m_Points[t.A];
				const float u = glm::dot(s, p) / det;
				if (!(u >= 0.0f && u <= 1.0f)) continue;
				const glm::vec3 q = glm::cross(s, ab);
				const float v = glm::dot(way, q) / det;
				if (!(v >= 0.0f && u + v <= 1.0f)) continue;
				const float d = glm::dot(ac, q) / det;
				if (!(d >= 0.0f && d <= most)) continue;
				most = d;
				best = &t;
				weights = { 1.0f - u - v, u, v };
			}
		}
		return best ? At(*best, weights, most) : Hit{};
	}

	MeshSearch::Hit MeshSearch::Closest(const glm::vec3& point) const {
		if (m_Boxes.empty()) return {};
		const Triangle* best = nullptr;
		glm::vec3 weights(0.0f);
		float least = std::numeric_limits<float>::infinity();
		uint32_t stack[kMaxDepth];
		int top = 0;
		stack[top++] = 0;
		while (top > 0) {
			const Box& box = m_Boxes[stack[--top]];
			if (DistanceSquared(box.Min, box.Max, point) >= least) continue;
			if (box.Count == 0) {
				const float l = DistanceSquared(m_Boxes[box.First].Min, m_Boxes[box.First].Max, point);
				const float r = DistanceSquared(m_Boxes[box.First + 1].Min, m_Boxes[box.First + 1].Max, point);
				stack[top++] = l <= r ? box.First + 1 : box.First;
				stack[top++] = l <= r ? box.First : box.First + 1;
				continue;
			}
			for (uint32_t i = box.First; i < box.First + box.Count; i++) {
				const Triangle& t = m_Triangles[i];
				const glm::vec3 w = ClosestWeights(point, m_Points[t.A], m_Points[t.B], m_Points[t.C]);
				const glm::vec3 away = m_Points[t.A] * w.x + m_Points[t.B] * w.y + m_Points[t.C] * w.z - point;
				const float d = glm::dot(away, away);
				if (!(d < least)) continue;
				least = d;
				best = &t;
				weights = w;
			}
		}
		return best ? At(*best, weights, std::sqrt(least)) : Hit{};
	}

}
