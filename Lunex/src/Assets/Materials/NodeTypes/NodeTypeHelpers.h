#pragma once

/**
 * @file NodeTypeHelpers.h
 * @brief What the definitions of the material node types share: pin builders, header colors
 * of Blender, and the predicates their visibility rules use.
 */

#include "Graph/NodeGraph.h"
#include "Assets/Materials/MaterialGraph.h"

#include <glm/glm.hpp>
#include <string>

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	inline Pin In(const char* name, PinType type, const glm::vec4& def = glm::vec4(0.0f), glm::vec2 range = glm::vec2(0.0f)) {
		Pin p; p.Name = name; p.Type = type; p.DefaultValue = def; p.Range = range; return p;
	}
	inline Pin F(const char* name, float def, float min = 0.0f, float max = 0.0f) { return In(name, PinType::Float, glm::vec4(def), { min, max }); }
	inline Pin C(const char* name, const glm::vec4& def) { return In(name, PinType::Color, def); }
	inline Pin V(const char* name, const glm::vec3& def = glm::vec3(0.0f)) { return In(name, PinType::Vec3, glm::vec4(def, 0.0f)); }
	inline Pin Implicit(const char* name, PinType type) { Pin p = In(name, type); p.HideValue = true; return p; }
	inline Pin Out(const char* name, PinType type) { Pin p; p.Name = name; p.Type = type; return p; }
	inline Pin Labeled(Pin p, const char* label) { p.Label = label; return p; }
	inline Pin P(Pin p, const char* panel) { p.Panel = panel; return p; }

	// Blender node header colors
	inline const glm::vec4 kInput(0.514f, 0.192f, 0.290f, 1.0f);
	inline const glm::vec4 kOutput(0.388f, 0.075f, 0.153f, 1.0f);
	inline const glm::vec4 kShader(0.169f, 0.396f, 0.169f, 1.0f);
	inline const glm::vec4 kTexture(0.475f, 0.275f, 0.114f, 1.0f);
	inline const glm::vec4 kColor(0.427f, 0.412f, 0.153f, 1.0f);
	inline const glm::vec4 kVector(0.235f, 0.235f, 0.514f, 1.0f);
	inline const glm::vec4 kConverter(0.141f, 0.384f, 0.514f, 1.0f);
	inline const glm::vec4 kLegacy(0.30f, 0.30f, 0.30f, 1.0f);

	inline std::string Prop(const Node& n, const char* key, const char* fallback = "") {
		auto it = n.Properties.find(key);
		return it != n.Properties.end() ? it->second : fallback;
	}

	inline bool IsUnaryMath(const std::string& op) {
		static const char* unary[] = { "Square Root", "Inverse Square Root", "Absolute", "Exponent", "Sign", "Round", "Floor",
			"Ceil", "Truncate", "Fraction", "Sine", "Cosine", "Tangent", "Arcsine", "Arccosine", "Arctangent",
			"Hyperbolic Sine", "Hyperbolic Cosine", "Hyperbolic Tangent", "To Radians", "To Degrees" };
		for (const char* u : unary) if (op == u) return true;
		return false;
	}
	inline bool MathUsesC(const std::string& op) {
		return op == "Multiply Add" || op == "Compare" || op == "Smooth Minimum" || op == "Smooth Maximum" || op == "Wrap";
	}

}
