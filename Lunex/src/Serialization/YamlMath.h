#pragma once

/**
 * @file YamlMath.h
 * @brief glm vectors in YAML files: written as flow sequences ([x, y, z]) and read back with
 * node.as<glm::vec3>(). One definition for every serializer of the engine (scenes, prefabs...).
 */

#include <glm/glm.hpp>
#include <yaml-cpp/yaml.h>

namespace YAML {

	template<int N>
	struct GlmVectorConvert {
		using Vector = glm::vec<N, float, glm::defaultp>;

		static Node encode(const Vector& value) {
			Node node;
			for (int i = 0; i < N; i++) node.push_back(value[i]);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}

		static bool decode(const Node& node, Vector& value) {
			if (!node.IsSequence() || node.size() != static_cast<size_t>(N)) return false;
			for (int i = 0; i < N; i++) value[i] = node[i].as<float>();
			return true;
		}
	};

	template<> struct convert<glm::vec2> : GlmVectorConvert<2> {};
	template<> struct convert<glm::vec3> : GlmVectorConvert<3> {};
	template<> struct convert<glm::vec4> : GlmVectorConvert<4> {};

	// Found by argument-dependent lookup from any namespace: out << glm::vec3(...)
	template<int N>
	inline Emitter& EmitGlmVector(Emitter& out, const glm::vec<N, float, glm::defaultp>& value) {
		out << Flow << BeginSeq;
		for (int i = 0; i < N; i++) out << value[i];
		return out << EndSeq;
	}
	inline Emitter& operator<<(Emitter& out, const glm::vec2& value) { return EmitGlmVector<2>(out, value); }
	inline Emitter& operator<<(Emitter& out, const glm::vec3& value) { return EmitGlmVector<3>(out, value); }
	inline Emitter& operator<<(Emitter& out, const glm::vec4& value) { return EmitGlmVector<4>(out, value); }

}
