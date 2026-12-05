#pragma once

/**
 * @file GlslTypes.h
 * @brief GLSL types of the material graph code generator and the conversions between them.
 */

#include "Graph/NodeGraph.h"

#include <cstdio>
#include <string>

namespace Lunex::MaterialGraph::Codegen {

	enum class GlslType { Float, Vec2, Vec3, Vec4, BSDF };
	using T = GlslType;

	// Type of the value a socket carries
	inline T TypeOf(Graph::PinType p) {
		switch (p) {
			case Graph::PinType::Vec2: return T::Vec2;
			case Graph::PinType::Vec3: return T::Vec3;
			case Graph::PinType::Color:
			case Graph::PinType::Texture: return T::Vec4;
			case Graph::PinType::Shader: return T::BSDF;
			default: return T::Float;
		}
	}

	inline const char* GL(T t) {
		switch (t) {
			case T::Vec2: return "vec2";
			case T::Vec3: return "vec3";
			case T::Vec4: return "vec4";
			case T::BSDF: return "LnxBSDF";
			default: return "float";
		}
	}

	// Expression `e` of type `from` as a `to` (Blender's implicit conversions between sockets)
	inline std::string Conv(const std::string& e, T from, T to) {
		if (from == to) return e;
		if (to == T::BSDF || from == T::BSDF) return "lnx_bsdf_default()";
		switch (to) {
			case T::Float:
				if (from == T::Vec4) return "lnx_luma((" + e + ").rgb)";
				return "lnx_avg(" + e + ")";
			case T::Vec2:
				if (from == T::Float) return "vec2(" + e + ")";
				return "(" + e + ").xy";
			case T::Vec3:
				if (from == T::Float) return "vec3(" + e + ")";
				if (from == T::Vec2) return "vec3(" + e + ", 0.0)";
				return "(" + e + ").xyz";
			case T::Vec4:
				if (from == T::Float) return "vec4(vec3(" + e + "), 1.0)";
				if (from == T::Vec2) return "vec4(" + e + ", 0.0, 1.0)";
				return "vec4(" + e + ", 1.0)";
			default: return e;
		}
	}

	inline std::string Lit(float v) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%.6f", v);
		return buf;
	}

}
