// Vertex groups of any mesh: values, list tools, makers and surface sampling
#include "../Suite.h"
#include "Animation/Skin/VertexGroups.h"
#include <cstdio>
#include <cmath>

namespace Suite_VertexGroups {

using namespace Lunex::Anim;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int RunSuite() {
	// Two squares side by side on the ground (y = 0), one submesh each
	const std::vector<uint32_t> quad = { 0, 2, 1, 1, 2, 3 };
	std::vector<GroupMesh> meshes(2);
	for (int m = 0; m < 2; m++) {
		const float x = static_cast<float>(m);
		meshes[m].Positions = { { x, 0, 0 }, { x + 1, 0, 0 }, { x, 0, 1 }, { x + 1, 0, 1 } };
		meshes[m].Normals.assign(4, { 0, 1, 0 });
		meshes[m].Colors.assign(4, { 0.25f, 0.5f, 0.75f, 1.0f });
		meshes[m].Indices = &quad;
		meshes[m].MaterialSlot = static_cast<uint32_t>(m);
	}
	const std::vector<size_t> counts = VertexCounts(meshes);

	SkinWeights w;
	const int a = w.AddGroup("A");
	Shape(w, counts);
	CHECK(Fits(w, counts) && !Fits(w, std::vector<size_t>{ 4, 5 }), "fits");
	w.Set(1, 2, a, 0.25f);
	CHECK(GroupValues(w, 0, "", true, 4) == std::vector<float>(4, 1.0f), "no name: all 1");
	CHECK(GroupValues(w, 0, "Nope", true, 4) == std::vector<float>(4, 0.0f), "no group: all 0");
	CHECK(GroupValues(w, 1, "A", false, 4)[2] == 0.25f && GroupValues(w, 1, "A", true, 4)[2] == 0.75f, "value and inverse");
	CHECK(GroupValues(w, 1, "A", false, 5) == std::vector<float>(5, 0.0f), "another mesh: not used");

	CHECK(FreeGroupName(w, "A") == "A.001", "free name");
	const int copy = CopyGroup(w, a);
	CHECK(copy == 1 && w.Get(1, 2, copy) == 0.25f, "copy");
	std::vector<uint8_t> locked = { 1, 0 };
	ReorderGroups(w, locked, { 1, 0 });
	CHECK(w.Groups[1] == "A" && locked[1] == 1 && locked[0] == 0 && w.Get(1, 2, 1) == 0.25f, "swap");
	ReorderGroups(w, locked, { 1 });
	CHECK(w.Groups.size() == 1 && w.Groups[0] == "A" && w.Get(1, 2, 0) == 0.25f && w.InfluenceCount() == 1, "remove by order");

	const GroupLayer height = LayerFromHeight(meshes, 0);
	CHECK(height[0][0] == 0.0f && height[1][1] == 1.0f && std::abs(height[0][1] - 0.5f) < 1e-6f, "height");
	CHECK(LayerFromSlope(meshes)[0][0] == 1.0f, "slope");
	CHECK(LayerFromColor(meshes, 1)[1][3] == 0.5f, "color");
	CHECK(LayerFromMaterial(meshes, 1)[0][0] == 0.0f && LayerFromMaterial(meshes, 1)[1][0] == 1.0f, "material");
	for (const auto& layer : LayerFromNoise(meshes, 0.3f, 4.0f)) for (const float v : layer) CHECK(v >= 0.0f && v <= 1.0f, "noise range %f", v);

	// Smoothing crosses the seam between the submeshes: both sides stay equal
	GroupLayer smooth = height;
	SmoothLayer(smooth, meshes, 2);
	CHECK(smooth[0][1] == smooth[1][0] && smooth[0][0] > 0.0f && smooth[1][1] < 1.0f, "smooth");

	// Sampling: only where the density is, evenly by area
	const GroupLayer right = LayerFromMaterial(meshes, 1);
	const auto points = SampleSurface(meshes, right, {}, 2000, 7);
	CHECK(points.size() == 2000, "count %zu", points.size());
	float mean = 0.0f;
	bool inside = true;
	for (const SurfacePoint& p : points) { mean += p.Position.x; inside = inside && p.Position.x >= 0.9999f && p.Position.x <= 2.0001f && p.Normal.y > 0.99f && std::abs(p.Size - 1.0f) < 1e-4f; }
	CHECK(inside, "points on the dense square");
	CHECK(std::abs(mean / 2000.0f - 1.5f) < 0.03f, "even %f", mean / 2000.0f);
	CHECK(SampleSurface(meshes, LayerFromColor(meshes, 3), height, 100, 1)[0].Size <= 1.0f, "size");
	GroupLayer none = right;
	for (auto& layer : none) for (float& v : layer) v = 0.0f;
	CHECK(SampleSurface(meshes, none, {}, 10, 1).empty(), "no density: no points");

	printf("%d passed, %d failed\n", pass, fail);
	return fail ? 1 : 0;
}

}

static LunexTests::Registrar s_Register("VertexGroups", &Suite_VertexGroups::RunSuite);
