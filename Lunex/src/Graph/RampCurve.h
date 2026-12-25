#pragma once

/**
 * @file RampCurve.h
 * @brief The values of Blender's Color Ramp and curve widgets: how the nodes store them as text and
 * what they give at a point. Shared by every node editor (materials, geometry).
 */

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex::Graph {

	// Curve points, stored as "x,y;x,y"
	struct CurvePoint { float X = 0.0f, Y = 0.0f; };
	std::vector<CurvePoint> ParseCurve(const std::string& text);
	std::string WriteCurve(const std::vector<CurvePoint>& points);
	// Monotone cubic tangents (Fritsch-Carlson), one per point: smooth like Blender's auto handles
	std::vector<float> CurveTangents(const std::vector<CurvePoint>& points);
	float EvaluateCurve(const std::vector<CurvePoint>& points, float x);

	// Color ramp stops, stored as "pos:r,g,b,a;pos:r,g,b,a"
	struct RampStop { float Position = 0.0f; glm::vec4 Color{ 1.0f }; };
	std::vector<RampStop> ParseRamp(const std::string& text);
	std::string WriteRamp(const std::vector<RampStop>& stops);
	// `interpolation`: "Linear", "Ease" or "Constant"
	glm::vec4 EvaluateRamp(const std::vector<RampStop>& stops, const std::string& interpolation, float x);

}
