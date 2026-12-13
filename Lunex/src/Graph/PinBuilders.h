#pragma once

/**
 * @file PinBuilders.h
 * @brief Short builders for the pins of node type definitions (every node domain uses them).
 */

#include "NodeGraph.h"

#include <glm/glm.hpp>
#include <string>

namespace Lunex::Graph::PinBuilders {

	inline Pin In(const char* name, PinType type, const glm::vec4& def = glm::vec4(0.0f), glm::vec2 range = glm::vec2(0.0f)) {
		Pin p; p.Name = name; p.Type = type; p.DefaultValue = def; p.Range = range; return p;
	}
	inline Pin F(const char* name, float def, float min = 0.0f, float max = 0.0f) { return In(name, PinType::Float, glm::vec4(def), { min, max }); }
	inline Pin I(const char* name, int def, int min = 0, int max = 0) {
		return In(name, PinType::Int, glm::vec4(static_cast<float>(def)), { static_cast<float>(min), static_cast<float>(max) });
	}
	inline Pin B(const char* name, bool def) { return In(name, PinType::Bool, glm::vec4(def ? 1.0f : 0.0f)); }
	inline Pin C(const char* name, const glm::vec4& def) { return In(name, PinType::Color, def); }
	inline Pin V(const char* name, const glm::vec3& def = glm::vec3(0.0f)) { return In(name, PinType::Vec3, glm::vec4(def, 0.0f)); }
	inline Pin Implicit(const char* name, PinType type) { Pin p = In(name, type); p.HideValue = true; return p; }
	inline Pin Out(const char* name, PinType type) { Pin p; p.Name = name; p.Type = type; return p; }
	inline Pin Labeled(Pin p, const char* label) { p.Label = label; return p; }
	inline Pin P(Pin p, const char* panel) { p.Panel = panel; return p; }
	inline Pin Multi(Pin p) { p.MultiInput = true; p.HideValue = true; return p; }

	inline std::string Prop(const Node& n, const char* key, const char* fallback = "") {
		auto it = n.Properties.find(key);
		return it != n.Properties.end() ? it->second : fallback;
	}

}
