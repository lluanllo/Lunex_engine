// The normals of an imported model through the geometry nodes (Geometry/Conversion/ModelNormals)
#include "../Suite.h"
#include "Geometry/Conversion/ModelNormals.h"
#include "Geometry/Operations/MeshOperations.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cstdio>

namespace Suite_ModelNormals {

	using namespace Lunex::Geo;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	struct Imported { GeoMesh Mesh; std::vector<glm::vec3> Normals; std::vector<uint8_t> Smooth; };

	// A cube of triangles whose normals lean out of each face (as a bevel that was baked away): six groups that meet at
	// hard edges, and none is the normal of its face
	static Imported Cube() {
		Imported m;
		for (int i = 0; i < 8; i++) m.Mesh.AddPoint(glm::vec3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1));
		for (int axis = 0; axis < 3; axis++) for (int side = 0; side < 2; side++) {
			const int u = 1 << ((axis + 1) % 3), v = 1 << ((axis + 2) % 3), base = side << axis;
			int p[4] = { base, base | u, base | u | v, base | v };
			if (!side) std::swap(p[1], p[3]);
			m.Mesh.AddFace({ p[0], p[1], p[2] });
			m.Mesh.AddFace({ p[0], p[2], p[3] });
			glm::vec3 out(0.0f);
			out[axis] = side ? 1.0f : -1.0f;
			for (int i : { 0, 1, 2, 0, 2, 3 }) m.Normals.push_back(glm::normalize(out * 4.0f + m.Mesh.Positions[p[i]]));
		}
		m.Smooth.assign(m.Mesh.FaceCount(), 1);
		m.Mesh.SyncAttributeSizes();
		return m;
	}

	// The biggest difference, in degrees
	static float Worst(const std::vector<glm::vec3>& a, const std::vector<glm::vec3>& b) {
		if (a.size() != b.size()) return 180.0f;
		float worst = 0.0f;
		for (size_t i = 0; i < a.size(); i++) worst = std::max(worst, glm::length(a[i] - b[i]));
		return glm::degrees(worst);
	}

	static int Run() {
		{
			Imported m = Cube();
			Check(Worst(ModelNormals::Corners(m.Mesh, m.Smooth), m.Normals) > 20.0f, "without them, the cube is shaded as a ball");
			ModelNormals::Keep(m.Mesh, m.Normals, m.Smooth);
			Check(Worst(ModelNormals::Corners(m.Mesh, m.Smooth), m.Normals) < 0.05f, "they come out as they came in");

			// Turned in every way, moved and made bigger
			const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), 2.1f, glm::normalize(glm::vec3(1, 2, -0.5f)));
			GeoMesh turned = m.Mesh;
			std::vector<glm::vec3> wanted;
			for (glm::vec3& p : turned.Positions) p = glm::vec3(turn * glm::vec4(p * 3.0f, 1.0f)) + glm::vec3(5, 0, 1);
			for (const glm::vec3& n : m.Normals) wanted.push_back(glm::vec3(turn * glm::vec4(n, 0.0f)));
			Check(Worst(ModelNormals::Corners(turned, m.Smooth), wanted) < 0.05f, "and turn with the mesh");

			// Two in one mesh
			GeoMesh both = m.Mesh;
			both.Append(turned);
			std::vector<glm::vec3> all = m.Normals;
			all.insert(all.end(), wanted.begin(), wanted.end());
			Check(Worst(ModelNormals::Corners(both, std::vector<uint8_t>(both.FaceCount(), 1)), all) < 0.05f, "joined, each keeps its own");

			// Smaller faces: the edges are still hard, the new corners lean as the ones around them
			const GeoMesh fine = MeshOperations::Subdivide(m.Mesh, 2, false);
			const std::vector<glm::vec3> normals = ModelNormals::Corners(fine, std::vector<uint8_t>(fine.FaceCount(), 1)), faces = fine.FaceNormals();
			float lean = 0.0f;
			for (size_t f = 0; f < fine.FaceCount(); f++) for (int c = fine.FaceStart(f); c < fine.FaceStart(f) + fine.FaceSize(f); c++)
				lean = std::max(lean, glm::degrees(std::acos(glm::clamp(glm::dot(normals[c], faces[f]), -1.0f, 1.0f))));
			printf("subdivided: %.1f degrees from the face at most\n", lean);
			Check(lean < 20.0f, "subdivided, the edges stay hard");

			GeoMesh flipped = m.Mesh;
			MeshOperations::FlipFaces(flipped, std::vector<uint8_t>(flipped.FaceCount(), 1));
			const std::vector<glm::vec3> inside = ModelNormals::Corners(flipped, m.Smooth), back = flipped.FaceNormals();
			bool ok = true;
			for (size_t c = 0; c < inside.size(); c++) ok = ok && glm::dot(inside[c], back[c / 3]) > 0.99f;
			Check(ok, "turned inside out, they are the ones of the new side");
		}
		{
			// A mesh whose normals are the average already: nothing to keep
			Imported m = Cube();
			const std::vector<glm::vec3> average = ModelNormals::Corners(m.Mesh, m.Smooth);
			ModelNormals::Keep(m.Mesh, average, m.Smooth);
			Check(m.Mesh.CornerAttributes.Empty(), "nothing is stored when they are the average");
			Check(Worst(ModelNormals::Corners(m.Mesh, std::vector<uint8_t>(m.Mesh.FaceCount(), 0)), average) > 20.0f, "flat faces have their own");
		}
		printf("ModelNormals: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("ModelNormals", Run);
}
