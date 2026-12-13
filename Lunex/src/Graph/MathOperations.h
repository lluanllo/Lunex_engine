#pragma once

/**
 * @file MathOperations.h
 * @brief The operations of the Math and Vector Math nodes (Blender's lists, in its order), which
 * sockets each one uses, and their CPU evaluation. Material graphs compile the same operations to
 * GLSL (material_graph/math.glsl, same indices); geometry nodes run them here.
 */

#include "NodeGraph.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex::Graph::MathOperations {

	const std::vector<std::string>& MathList();
	int MathIndex(const std::string& operation);   // -1 when unknown
	bool IsUnaryMath(const std::string& operation);
	bool MathUsesC(const std::string& operation);
	float EvaluateMath(int operation, float a, float b, float c);
	// Visibility rule of the A / B / C sockets of a Math node
	bool MathPinVisible(const Node& node, const Pin& pin);

	const std::vector<std::string>& VectorMathList();
	int VectorMathIndex(const std::string& operation);
	// Operations whose result is the Value output (Dot Product, Distance, Length)
	bool VectorMathGivesValue(const std::string& operation);
	glm::vec3 EvaluateVectorMath(int operation, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float scale);
	float EvaluateVectorMathValue(int operation, const glm::vec3& a, const glm::vec3& b);
	bool VectorMathPinVisible(const Node& node, const Pin& pin);

	// Map Range: Linear, Stepped Linear, Smooth Step, Smoother Step
	float MapRange(float value, float fromMin, float fromMax, float toMin, float toMax, float steps, int interpolation, bool clamp);

}
