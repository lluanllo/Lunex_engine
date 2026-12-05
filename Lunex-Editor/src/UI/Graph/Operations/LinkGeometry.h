#pragma once

/**
 * @file LinkGeometry.h
 * @brief Shape of the links of the canvas, to hit them with the mouse tools (knife,
 * reroute stroke, drop a node on a link).
 */

#include <imgui.h>

#include <vector>

namespace Lunex::UI::LinkGeometry {

	// Bezier of a link from an output at p0 to an input at p3, with the tangent easing of
	// imgui-node-editor (`strength` = its LinkStrength). Writes `segments` + 1 points
	void Curve(const ImVec2& p0, const ImVec2& p3, float strength, std::vector<ImVec2>& points, int segments = 24);
	// Intersection of segments ab and cd (`at` receives the point)
	bool SegmentsIntersect(const ImVec2& a, const ImVec2& b, const ImVec2& c, const ImVec2& d, ImVec2* at);
	// True when any segment of the polyline crosses any segment of the other one
	bool PolylinesCross(const std::vector<ImVec2>& a, const std::vector<ImVec2>& b, ImVec2* at);

}
