#include "stpch.h"
#include "GpuVertex.h"

#include <glm/gtc/packing.hpp>

namespace Lunex {

	namespace {
		int Part(float v, float most) {
			v = std::clamp(v, -1.0f, 1.0f) * most;   // (NaN: 0)
			return v == v ? static_cast<int>(v < 0.0f ? v - 0.5f : v + 0.5f) : 0;
		}
		uint32_t Pack10(const glm::vec3& v) {
			return (static_cast<uint32_t>(Part(v.x, 511.0f)) & 1023u) | (static_cast<uint32_t>(Part(v.y, 511.0f)) & 1023u) << 10 |
				(static_cast<uint32_t>(Part(v.z, 511.0f)) & 1023u) << 20;
		}
		glm::vec3 Unpack10(uint32_t v) {
			const auto part = [&](int shift) { return static_cast<float>(static_cast<int32_t>(v << (22 - shift)) >> 22) / 511.0f; };
			return glm::max(glm::vec3(part(0), part(10), part(20)), glm::vec3(-1.0f));
		}
	}

	GpuVertex PackVertex(const Vertex& v) {
		GpuVertex g;
		g.Position = v.Position;
		g.Normal[0] = (static_cast<uint32_t>(Part(v.Normal.x, 32767.0f)) & 0xFFFFu) | static_cast<uint32_t>(Part(v.Normal.y, 32767.0f)) << 16;
		g.Normal[1] = static_cast<uint32_t>(Part(v.Normal.z, 32767.0f)) & 0xFFFFu;
		g.Tangent = Pack10(v.Tangent);
		g.Bitangent = Pack10(v.Bitangent);
		g.TexCoords = v.TexCoords;
		g.TexCoords1 = v.TexCoords1;
		if (v.Color == glm::vec4(1.0f)) g.Color[0] = g.Color[1] = 0x3C003C00u;   // (nearly all of them)
		else {
			g.Color[0] = glm::packHalf2x16(glm::vec2(v.Color.x, v.Color.y));
			g.Color[1] = glm::packHalf2x16(glm::vec2(v.Color.z, v.Color.w));
		}
		return g;
	}

	void PackVertices(const Vertex* from, size_t count, GpuVertex* to) {
		for (size_t i = 0; i < count; i++) to[i] = PackVertex(from[i]);
	}

	std::vector<GpuVertex> PackVertices(const std::vector<Vertex>& vertices) {
		std::vector<GpuVertex> out(vertices.size());
		PackVertices(vertices.data(), vertices.size(), out.data());
		return out;
	}

	Vertex UnpackVertex(const GpuVertex& g) {
		const auto part = [](uint32_t v) { return std::max(static_cast<float>(static_cast<int16_t>(v & 0xFFFFu)) / 32767.0f, -1.0f); };
		Vertex v{};
		v.Position = g.Position;
		v.Normal = { part(g.Normal[0]), part(g.Normal[0] >> 16), part(g.Normal[1]) };
		v.Tangent = Unpack10(g.Tangent);
		v.Bitangent = Unpack10(g.Bitangent);
		v.TexCoords = g.TexCoords;
		v.TexCoords1 = g.TexCoords1;
		v.Color = glm::vec4(glm::unpackHalf2x16(g.Color[0]), glm::unpackHalf2x16(g.Color[1]));
		return v;
	}

}
