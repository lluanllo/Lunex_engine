// Levels of detail (MeshLods): what is simplified, how far it moves, and which level a view takes
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Lod/MeshLods.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Suite_MeshLod {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	void Vertex(LodSource& s, const glm::vec3& p, const glm::vec3& n, const glm::vec2& uv) {
		s.Positions.push_back(p);
		s.Normals.push_back(n);
		s.UVs.push_back(uv);
	}

	// (n + 1) x (n + 1) vertices joined into a grid
	void Quads(LodSource& s, uint32_t n, uint32_t first) {
		for (uint32_t y = 0; y < n; y++)
			for (uint32_t x = 0; x < n; x++) {
				const uint32_t a = first + y * (n + 1) + x, b = a + 1, c = a + n + 1, d = c + 1;
				s.Indices.insert(s.Indices.end(), { a, b, d, a, d, c });
			}
	}

	LodSource Grid(uint32_t n) {
		LodSource s;
		for (uint32_t y = 0; y <= n; y++)
			for (uint32_t x = 0; x <= n; x++) {
				const glm::vec2 uv(static_cast<float>(x) / n, static_cast<float>(y) / n);
				Vertex(s, glm::vec3(uv, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), uv);
			}
		Quads(s, n, 0);
		return s;
	}

	// Radius 1, from the faces of a cube; closed (the faces share their edges)
	LodSource Sphere(uint32_t n) {
		LodSource s;
		std::vector<uint32_t> indices;
		for (int face = 0; face < 6; face++) {
			const int axis = face / 2;
			const float side = face % 2 ? -1.0f : 1.0f;
			for (uint32_t y = 0; y <= n; y++)
				for (uint32_t x = 0; x <= n; x++) {
					glm::vec3 p(0.0f);
					p[axis] = side;
					p[(axis + 1) % 3] = (static_cast<float>(x) / n * 2.0f - 1.0f) * side;
					p[(axis + 2) % 3] = static_cast<float>(y) / n * 2.0f - 1.0f;
					p = glm::normalize(p);
					Vertex(s, p, p, glm::vec2(0.0f));
				}
			Quads(s, n, face * (n + 1) * (n + 1));
		}
		return s;
	}

	void Spheres() {
		const LodSource s = Sphere(32);
		const MeshLods lods = BuildMeshLods(s);
		Check(lods.Levels.size() >= 3, "a dense sphere has several levels");
		size_t previous = s.Indices.size();
		float error = 0.0f;
		bool fewer = true, growing = true, inRange = true, near = true;
		for (const MeshLods::Level& level : lods.Levels) {
			fewer &= level.Count % 3 == 0 && level.Count * 4 <= previous * 3 && level.First + level.Count <= lods.Indices.size();
			growing &= level.Error >= error && level.Error > 0.0f;
			previous = level.Count;
			error = level.Error;
			float furthest = 0.0f;
			for (uint32_t i = level.First; i + 2 < level.First + level.Count; i += 3) {
				glm::vec3 centre(0.0f);
				for (int c = 0; c < 3; c++) {
					const uint32_t v = lods.Indices[i + c];
					if (v >= s.Positions.size()) { inRange = false; continue; }
					centre += s.Positions[v] / 3.0f;
				}
				furthest = std::max(furthest, std::abs(1.0f - glm::length(centre)));
			}
			// (the error is an average of the distances to the planes, not the furthest of them)
			near &= furthest <= level.Error * 2.0f + 0.002f;
			printf("  sphere level: %u triangles, error %.4f, furthest %.4f\n", level.Count / 3, level.Error, furthest);
		}
		Check(fewer, "each level has fewer triangles than the one before");
		Check(growing, "the error grows along the chain");
		Check(inRange, "every index is a vertex of the mesh");
		Check(near, "the surface is where the error says");
	}

	void Flat() {
		LodSource cube;
		for (int i = 0; i < 8; i++) {
			const glm::vec3 p(i & 1, (i >> 1) & 1, (i >> 2) & 1);
			Vertex(cube, p, glm::normalize(p - 0.5f), glm::vec2(0.0f));
		}
		cube.Indices = { 0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5 };
		Check(BuildMeshLods(cube).Levels.empty(), "a cube is too small to have levels");

		const LodSource grid = Grid(64);
		const MeshLods lods = BuildMeshLods(grid);
		Check(!lods.Levels.empty() && lods.Levels.back().Count * 6 < grid.Indices.size(), "a flat grid collapses a lot");
		bool flat = true, outline = true;
		for (const MeshLods::Level& level : lods.Levels) {
			flat &= level.Error < 0.001f;
			float area = 0.0f;
			for (uint32_t i = level.First; i + 2 < level.First + level.Count; i += 3) {
				const glm::vec3 a = grid.Positions[lods.Indices[i]], b = grid.Positions[lods.Indices[i + 1]], c = grid.Positions[lods.Indices[i + 2]];
				area += glm::cross(b - a, c - a).z * 0.5f;
			}
			outline &= std::abs(area - 1.0f) < 0.001f;
		}
		Check(flat, "without moving");
		Check(outline, "and keeps its outline");
	}

	void Choosing() {
		const MeshLods::Level levels[2] = { { 0, 3, 0.01f }, { 3, 3, 0.1f } };
		// (1000 pixels for one unit at distance 1)
		auto at = [&](float distance, float maxPixels, float scale = 1.0f) { return ChooseLod(levels, 2, scale, distance, 1000.0f, maxPixels); };
		Check(at(5.0f, 1.0f) == -1 && at(20.0f, 1.0f) == 0 && at(200.0f, 1.0f) == 1, "coarser the further away");
		Check(at(0.0f, 1.0f) == -1 && at(-3.0f, 1.0f) == -1, "inside the sphere: the full mesh");
		Check(at(20.0f, 1.0f, 4.0f) == -1 && at(20.0f, 4.0f, 4.0f) == 0, "bigger objects and finer limits");
		Check(at(1.0e9f, 0.0f) == -1, "no pixels allowed: the full mesh");
		// Orthographic: distance 1 whatever it is
		Check(ChooseLod(levels, 2, 1.0f, 1.0f, 50.0f, 1.0f) == 0 && ChooseLod(levels, 2, 1.0f, 1.0f, 5.0f, 1.0f) == 1, "orthographic views by their scale");
		Check(ChooseLod(levels, 0, 1.0f, 100.0f, 1000.0f, 1.0f) == -1, "no levels yet");
	}

	int RunSuite() {
		Spheres();
		Flat();
		Choosing();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("MeshLod", &Suite_MeshLod::RunSuite);
