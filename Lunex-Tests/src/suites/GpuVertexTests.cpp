// The vertex as the graphics card has it: what is lost by packing it
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Vulkan/GpuVertex.h"

#include <cstdio>
#include <random>

namespace Suite_GpuVertex {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	float Degrees(const glm::vec3& a, const glm::vec3& b) { return glm::degrees(std::atan2(glm::length(glm::cross(a, b)), glm::dot(a, b))); }

	int RunSuite() {
		std::mt19937 random(7);
		std::normal_distribution<float> any;
		const auto way = [&] { return glm::normalize(glm::vec3(any(random), any(random), any(random))); };
		float normal = 0.0f, tangent = 0.0f, length = 0.0f, color = 0.0f;
		bool exact = true;
		for (int i = 0; i < 20000; i++) {
			Vertex v{};
			v.Position = way() * 1000.0f;
			v.Normal = way() * (i % 3 ? 1.0f : 0.7f);   // (the middle points of cut edges are shorter)
			v.Tangent = way();
			v.Bitangent = way();
			v.TexCoords = { any(random) * 50.0f, any(random) };
			v.TexCoords1 = { any(random), any(random) };
			v.Color = glm::vec4(glm::abs(way()) * 4.0f, 0.5f);
			const Vertex u = UnpackVertex(PackVertex(v));
			exact &= u.Position == v.Position && u.TexCoords == v.TexCoords && u.TexCoords1 == v.TexCoords1;
			normal = std::max(normal, Degrees(u.Normal, v.Normal));
			length = std::max(length, std::abs(glm::length(u.Normal) - glm::length(v.Normal)));
			tangent = std::max({ tangent, Degrees(u.Tangent, v.Tangent), Degrees(u.Bitangent, v.Bitangent) });
			for (int k = 0; k < 4; k++) color = std::max(color, std::abs(u.Color[k] - v.Color[k]) / std::max(v.Color[k], 0.01f));
		}
		printf("worst: normal %.4f degrees, tangent %.3f, length %.6f, color %.4f %%\n", normal, tangent, length, color * 100.0f);
		Check(exact, "positions and UVs stay as they are");
		Check(normal < 0.01f, "normals turn less than 0.01 degrees");
		Check(tangent < 0.12f, "tangents turn less than 0.12 degrees");
		Check(length < 1e-4f, "short normals stay short");
		Check(color < 0.001f, "colors change less than 0.1 %");

		Vertex plain{};
		const Vertex same = UnpackVertex(PackVertex(plain));
		Check(same.Color == glm::vec4(1.0f), "white is white");
		Check(same.Tangent == glm::vec3(0.0f) && same.Normal == glm::vec3(0.0f), "no tangent is still none");
		for (int k = 0; k < 3; k++)
			for (const float side : { -1.0f, 1.0f }) {
				plain.Normal = plain.Tangent = plain.Bitangent = glm::vec3(0.0f);
				plain.Normal[k] = plain.Tangent[k] = plain.Bitangent[k] = side;
				const Vertex axis = UnpackVertex(PackVertex(plain));
				Check(axis.Normal == plain.Normal && axis.Tangent == plain.Tangent && axis.Bitangent == plain.Bitangent, "the axes are exact");
			}
		plain.Normal = glm::vec3(std::numeric_limits<float>::quiet_NaN());
		Check(UnpackVertex(PackVertex(plain)).Normal == glm::vec3(0.0f), "a broken normal is none");
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("GpuVertex", RunSuite);
}
