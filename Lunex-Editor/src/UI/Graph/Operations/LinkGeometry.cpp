#include "stpch.h"
#include "LinkGeometry.h"

#include <imgui_internal.h>   // IM_PI

#include <cmath>

namespace Lunex::UI::LinkGeometry {

	void Curve(const ImVec2& p0, const ImVec2& p3, float strength, std::vector<ImVec2>& pts, int segments) {
		pts.clear();
		// imgui-node-editor eases the tangent strength for short links
		float s = strength;
		const float dx = p3.x - p0.x, dy = p3.y - p0.y;
		const float half = std::sqrt(dx * dx + dy * dy) * 0.5f;
		if (half < s) s = s * std::sin(IM_PI * 0.5f * half / s);
		const ImVec2 p1(p0.x + s, p0.y), p2(p3.x - s, p3.y);
		for (int i = 0; i <= segments; i++) {
			const float t = static_cast<float>(i) / segments, u = 1.0f - t;
			const float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
			pts.push_back(ImVec2(w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x, w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y));
		}
	}

	bool SegmentsIntersect(const ImVec2& a, const ImVec2& b, const ImVec2& c, const ImVec2& d, ImVec2* at) {
		const float r_x = b.x - a.x, r_y = b.y - a.y, s_x = d.x - c.x, s_y = d.y - c.y;
		const float den = r_x * s_y - r_y * s_x;
		if (std::abs(den) < 1e-6f) return false;
		const float t = ((c.x - a.x) * s_y - (c.y - a.y) * s_x) / den;
		const float u = ((c.x - a.x) * r_y - (c.y - a.y) * r_x) / den;
		if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) return false;
		if (at) *at = ImVec2(a.x + t * r_x, a.y + t * r_y);
		return true;
	}

	bool PolylinesCross(const std::vector<ImVec2>& a, const std::vector<ImVec2>& b, ImVec2* at) {
		for (size_t i = 1; i < a.size(); i++)
			for (size_t j = 1; j < b.size(); j++)
				if (SegmentsIntersect(a[i - 1], a[i], b[j - 1], b[j], at)) return true;
		return false;
	}

}
