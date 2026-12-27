// VertexWeld: vertices that are the same are joined, and what makes a corner different keeps it apart
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Lod/MeshLods.h"
#include "Resources/Mesh/VertexWeld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>

namespace Suite_VertexWeld {

	using namespace Lunex;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	// A bumpy sheet of n x n quads, three vertices for each triangle, tangents that shake a little
	ModelMeshData Sheet(int n) {
		ModelMeshData mesh;
		const auto corner = [&](int x, int y) {
			Vertex v;
			v.Position = { x * 0.1f, std::sin(x * 0.7f) * std::cos(y * 0.5f) * 0.05f, y * 0.1f };
			v.Normal = { 0.0f, 1.0f, 0.0f };
			v.TexCoords = { x / float(n), y / float(n) };
			const float shake = 0.05f * std::sin(static_cast<float>(mesh.Vertices.size()) * 12.9f);
			v.Tangent = glm::normalize(glm::vec3(1.0f, 0.0f, shake));
			v.Bitangent = glm::normalize(glm::vec3(-shake, 0.0f, 1.0f)) * -1.0f;
			mesh.Indices.push_back(static_cast<uint32_t>(mesh.Vertices.size()));
			mesh.Vertices.push_back(v);
		};
		for (int y = 0; y < n; y++)
			for (int x = 0; x < n; x++) {
				corner(x, y); corner(x, y + 1); corner(x + 1, y);
				corner(x + 1, y); corner(x, y + 1); corner(x + 1, y + 1);
			}
		return mesh;
	}

	LodSource SourceOf(const ModelMeshData& mesh) {
		LodSource source;
		for (const Vertex& v : mesh.Vertices) { source.Positions.push_back(v.Position); source.Normals.push_back(v.Normal); source.UVs.push_back(v.TexCoords); }
		source.Indices = mesh.Indices;
		return source;
	}

	void Joins() {
		ModelMeshData mesh = Sheet(20);
		const ModelMeshData before = mesh;
		Check(BuildMeshLods(SourceOf(mesh)).Levels.empty(), "without neighbors there are no levels");
		Check(WeldVertices(mesh), "changed");
		Check(mesh.Vertices.size() == 21 * 21 && mesh.Indices.size() == before.Indices.size(), "one vertex for each corner of the sheet");
		OptimizeVertexOrder(mesh);
		Check(mesh.Vertices.size() == 21 * 21, "all of them are used");
		Check(!BuildMeshLods(SourceOf(mesh)).Levels.empty(), "and now it can be simplified");

		// The same triangles, with the same side out
		const auto key = [](const ModelMeshData& m, size_t i) {
			std::array<std::array<float, 3>, 3> t;
			for (int k = 0; k < 3; k++) { const glm::vec3& p = m.Vertices[m.Indices[i + k]].Position; t[k] = { p.x, p.y, p.z }; }
			std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
			return t;
		};
		std::set<std::array<std::array<float, 3>, 3>> a, b;
		for (size_t i = 0; i < before.Indices.size(); i += 3) { a.insert(key(before, i)); b.insert(key(mesh, i)); }
		Check(a == b, "the same triangles");
		bool unit = true;
		for (const Vertex& v : mesh.Vertices) unit &= std::abs(glm::length(v.Tangent) - 1.0f) < 1e-4f && v.Tangent.x > 0.99f;
		Check(unit, "mean tangents");
		Check(!WeldVertices(mesh), "nothing left to join");
	}

	// Two triangles that share an edge, after `change` to the second one's corners
	template<typename F> size_t Corners(F&& change) {
		ModelMeshData mesh = Sheet(1);
		mesh.BoneIDs.assign(6, glm::ivec4(1, 2, 0, 0)); mesh.BoneWeights.assign(6, glm::vec4(0.75f, 0.25f, 0.0f, 0.0f));
		mesh.BoneIDs2.assign(6, glm::ivec4(0)); mesh.BoneWeights2.assign(6, glm::vec4(0.0f));
		change(mesh);
		WeldVertices(mesh);
		Check(mesh.BoneIDs.size() == mesh.Vertices.size() && mesh.BoneWeights2.size() == mesh.Vertices.size(), "bones follow their vertices");
		return mesh.Vertices.size();
	}

	void KeepsApart() {
		const auto second = [](auto&& f) { return [f](ModelMeshData& m) { for (int i = 3; i < 6; i++) f(m, i); }; };
		Check(Corners([](ModelMeshData&) {}) == 4, "a quad has four");
		Check(Corners(second([](ModelMeshData& m, int i) { m.Vertices[i].Normal = { 1, 0, 0 }; })) == 6, "a hard edge");
		Check(Corners(second([](ModelMeshData& m, int i) { m.Vertices[i].TexCoords.x += 0.5f; })) == 6, "a seam of the UVs");
		Check(Corners(second([](ModelMeshData& m, int i) { m.Vertices[i].Color = { 1, 0, 0, 1 }; })) == 6, "colors");
		Check(Corners(second([](ModelMeshData& m, int i) { m.Vertices[i].Bitangent *= -1.0f; })) == 6, "a mirrored normal map");
		Check(Corners(second([](ModelMeshData& m, int i) { m.BoneWeights[i] = { 0.5f, 0.5f, 0, 0 }; })) == 6, "other weights");
		Check(Corners(second([](ModelMeshData& m, int i) { m.BoneIDs[i] = { 2, 1, 0, 0 }; m.BoneWeights[i] = { 0.25f, 0.75f, 0, 0 }; })) == 4, "the same weights in another order");
	}

	void Shapes() {
		ModelMeshData mesh = Sheet(1);
		// The shared corners (1 and 4, 2 and 3): the first pair moves alike, the second does not
		MorphTarget shape;
		shape.Name = "Up"; shape.DefaultWeight = 0.5f;
		shape.Vertices = { 1, 4, 2 };
		shape.PositionDeltas.assign(3, glm::vec3(0, 1, 0));
		shape.NormalDeltas.assign(3, glm::vec3(0));
		mesh.MorphTargets.push_back(shape);
		WeldVertices(mesh);
		OptimizeVertexOrder(mesh);
		Check(mesh.Vertices.size() == 5, "corners that a shape pulls apart stay apart");
		const MorphTarget& after = mesh.MorphTargets[0];
		Check(after.Name == "Up" && after.DefaultWeight == 0.5f && after.Vertices.size() == 2 && after.PositionDeltas.size() == 2, "the shape follows");
		bool right = true;
		for (uint32_t v : after.Vertices) right &= v < 5 && mesh.Vertices[v].Position != glm::vec3(0.0f);
		Check(right, "to its vertices");
	}

	void Broken() {
		ModelMeshData mesh = Sheet(1);
		mesh.Indices[2] = 99;
		Check(!WeldVertices(mesh) && mesh.Vertices.size() == 6, "wrong indices: untouched");
		ModelMeshData empty;
		Check(!WeldVertices(empty), "empty");
		OptimizeVertexOrder(empty);
		ModelMeshData thin = Sheet(1);
		thin.Vertices[1] = thin.Vertices[0];
		WeldVertices(thin);
		Check(thin.Indices.size() == 3, "a triangle without area goes away");
	}

	int RunSuite() {
		Joins();
		KeepsApart();
		Shapes();
		Broken();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("VertexWeld", &Suite_VertexWeld::RunSuite);
