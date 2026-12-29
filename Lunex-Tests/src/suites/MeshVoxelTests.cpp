// Foliage as bricks of voxels (MeshVoxels): each cut has every cell once, its shade is that of the leaves, and it survives its file
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Lod/MeshVoxels.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>

namespace Suite_MeshVoxels {

	using namespace Lunex;

	// Loose square leaves in a ball
	static FoliageSource Crown(int leaves, float radius, float size) {
		FoliageSource s;
		std::mt19937 random(7);
		std::uniform_real_distribution<float> u(-1.0f, 1.0f);
		const auto in = [&] { glm::vec3 p; do p = { u(random), u(random), u(random) }; while (glm::dot(p, p) > 1.0f || glm::dot(p, p) < 1e-4f); return p; };
		for (int i = 0; i < leaves; i++) {
			const glm::vec3 at = in() * radius, n = glm::normalize(in()), a = glm::normalize(glm::cross(n, std::abs(n.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0))) * size * 0.5f, b = glm::cross(n, a);
			const uint32_t first = static_cast<uint32_t>(s.Mesh.Positions.size());
			for (const glm::vec3& p : { at - a - b, at + a - b, at + a + b, at - a + b }) {
				s.Mesh.Positions.push_back(p); s.Mesh.Normals.push_back(n);
				s.Mesh.UVs.push_back({ 0.25f, 0.75f }); s.UV1s.push_back({ static_cast<float>(i) / leaves, 0.0f }); s.Colors.push_back({ 0.5f, 0.0f, 0.0f, 1.0f });
			}
			for (uint32_t k : { 0u, 1u, 2u, 0u, 2u, 3u }) s.Mesh.Indices.push_back(first + k);
		}
		return s;
	}

	using Triangles = std::vector<std::array<glm::vec3, 3>>;

	// The voxels of one size, as the triangles of their cubes
	static Triangles CubesOf(const MeshClusters& m, float size) {
		Triangles out;
		for (const VoxelBrick& b : m.Bricks) {
			if (b.Size != size) continue;
			for (int bit = 0; bit < 64; bit++) {
				if (!(b.Mask[bit >> 5] >> (bit & 31) & 1)) continue;
				const glm::vec3 low = b.Min + glm::vec3(bit & 3, bit >> 2 & 3, bit >> 4) * size;
				for (int axis = 0; axis < 3; axis++) for (int side = 0; side < 2; side++) {
					glm::vec3 u(0.0f), v(0.0f), at = low;
					u[(axis + 1) % 3] = v[(axis + 2) % 3] = size;
					at[axis] += side * size;
					out.push_back({ at, at + u, at + u + v });
					out.push_back({ at, at + u + v, at + v });
				}
			}
		}
		return out;
	}

	// How much of a square of 2 `radius` around the origin is covered, looking along `way`
	static double Shade(const Triangles& triangles, const glm::vec3& way, float radius) {
		constexpr int N = 256;
		std::vector<uint8_t> image(N * N, 0);
		const glm::vec3 right = glm::normalize(glm::cross(way, glm::vec3(0, 1, 0))), up = glm::normalize(glm::cross(right, way));
		const auto plane = [&](const glm::vec3& p) { return glm::vec2(glm::dot(p, right), glm::dot(p, up)) / radius * (N * 0.5f) + N * 0.5f; };
		for (const auto& t : triangles) {
			const glm::vec2 a = plane(t[0]), b = plane(t[1]), c = plane(t[2]);
			const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
			if (std::abs(area) < 1e-9f) continue;
			for (int y = std::max(0, int(std::min({ a.y, b.y, c.y }))); y <= std::min(N - 1, int(std::max({ a.y, b.y, c.y }))); y++)
				for (int x = std::max(0, int(std::min({ a.x, b.x, c.x }))); x <= std::min(N - 1, int(std::max({ a.x, b.x, c.x }))); x++) {
					const glm::vec2 p(x + 0.5f, y + 0.5f);
					const float u = ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / area, v = ((c.x - b.x) * (p.y - b.y) - (c.y - b.y) * (p.x - b.x)) / area, w = ((a.x - c.x) * (p.y - c.y) - (a.y - c.y) * (p.x - c.x)) / area;
					if (u >= 0 && v >= 0 && w >= 0) image[y * N + x] = 1;
				}
		}
		double sum = 0.0;
		for (uint8_t v : image) sum += v;
		return sum / (N * N);
	}

	static int Run() {
		int failed = 0, passed = 0;
		const auto check = [&](bool ok, const char* what) { if (ok) passed++; else { failed++; printf("FAIL %s\n", what); } };
		const FoliageSource crown = Crown(6000, 4.0f, 0.2f);
		const auto began = std::chrono::steady_clock::now();
		const MeshClusters m = BuildVoxelClusters(crown);
		printf("  %zu triangles: %.0f ms, %zu clusters (%u of triangles) in %d levels, %zu bricks, %zu voxels\n", crown.Mesh.Indices.size() / 3,
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(), m.Clusters.size(), m.TriangleClusters, m.Levels, m.Bricks.size(), m.Voxels.size());
		check(!m.Empty() && m.TriangleClusters == m.FinestCount && m.TriangleClusters < m.Clusters.size() && m.Levels > 4, "leaves, then several sizes of bricks");
		size_t bits = 0, triangles = 0;
		bool order = true, nested = true, inside = true;
		for (const VoxelBrick& b : m.Bricks) { order &= b.First == bits && (b.Mask[0] | b.Mask[1]) != 0 && std::abs(b.Sway - 0.5f) < 1e-3f; bits += std::popcount(b.Mask[0]) + std::popcount(b.Mask[1]); }
		check(order && bits == m.Voxels.size(), "a voxel for each bit, in order");
		for (size_t i = 0; i < m.Clusters.size(); i++) {
			const MeshCluster& c = m.Clusters[i];
			nested &= c.CoarserError > c.OwnError && glm::distance(glm::vec3(c.Own), glm::vec3(c.Coarser)) + c.Own.w <= c.Coarser.w * 1.0001f + 1e-4f;
			if (i < m.TriangleClusters) triangles += c.IndexCount / 3;
			inside &= c.IndexCount > 0 && size_t{ c.FirstIndex } + c.IndexCount <= m.Indices.size() && c.IndexCount <= (i < m.TriangleClusters ? kClusterTriangles * 3 : size_t{ kClusterBricks } * 6);
		}
		check(nested, "what replaces a cluster is around it and worse");
		check(inside && triangles == crown.Mesh.Indices.size() / 3, "every triangle once");

		// Light through the crown, from its leaves and from its voxels
		Triangles leaves;
		for (size_t i = 0; i < crown.Mesh.Indices.size(); i += 3) leaves.push_back({ crown.Mesh.Positions[crown.Mesh.Indices[i]], crown.Mesh.Positions[crown.Mesh.Indices[i + 1]], crown.Mesh.Positions[crown.Mesh.Indices[i + 2]] });
		for (int level = 0; level < 4; level++) {
			const float size = m.Bricks.front().Size * static_cast<float>(1 << level);
			const Triangles cubes = CubesOf(m, size);
			double real = 0.0, shade = 0.0, worst = 0.0;
			for (const glm::vec3& way : { glm::vec3(1, 0, 0), glm::vec3(1, 0.1f, 0.4f), glm::vec3(0.7f, -0.2f, 0.7f), glm::vec3(0.3f, 0.5f, 1), glm::vec3(0.4f, -1, 0.3f) }) {
				const double a = Shade(leaves, glm::normalize(way), 4.0f), b = Shade(cubes, glm::normalize(way), 4.0f);
				real += a / 5; shade += b / 5; worst = std::max(worst, std::abs(a - b));
			}
			printf("  voxels of %.3f m: %.3f covered, by its leaves %.3f; %.3f at worst\n", size, shade, real, worst);
			check(std::abs(shade - real) < 0.05 && worst < 0.14, "it lets as much light through");
		}

		// Every cut, seen as the GPU chooses it: each run is of one kind, and there is room for all
		const ClusterRuns runs = RunsOfClusters(m);
		bool apart = runs.VoxelRuns > 0 && runs.VoxelRuns < runs.Runs.size();
		for (size_t r = 0; r < runs.Runs.size(); r++) apart &= (runs.Runs[r].First >= m.TriangleClusters) == (r >= runs.VoxelRuns) && (r >= runs.VoxelRuns || runs.Runs[r].First + runs.Runs[r].Count <= m.TriangleClusters);
		check(apart, "no run has triangles and bricks");
		for (const float away : { 5.0f, 12.0f, 40.0f, 200.0f, 2000.0f }) {
			ClusterView view;
			view.Eye = { away, 0.0f, 0.0f }; view.PixelsPerUnit = 900.0f;
			std::vector<uint32_t> picked;
			const uint32_t most = RunsInView(runs, glm::mat4(1.0f), 1.0f, view, picked);
			uint32_t drawn = 0, bricks = 0;
			for (size_t i = 0; i < m.Clusters.size(); i++) if (DrawsCluster(m.Clusters[i], view.Eye, 900.0f, 1.0f)) { drawn++; if (i >= m.TriangleClusters) bricks += m.Clusters[i].IndexCount / 6; }
			printf("  from %.0f m: %u clusters, %u bricks, room for %u\n", away, drawn, bricks, most);
			check(drawn > 0 && drawn <= most, "something is drawn, and it fits");
		}

		const auto file = std::filesystem::temp_directory_path() / "lunex_voxels.lcl";
		MeshClusters back;
		check(SaveMeshClusters(file, m) && LoadMeshClusters(file, back) && back.TriangleClusters == m.TriangleClusters && back.Indices == m.Indices && back.Voxels.size() == m.Voxels.size()
			&& std::memcmp(back.Bricks.data(), m.Bricks.data(), m.Bricks.size() * sizeof(VoxelBrick)) == 0 && std::memcmp(back.Voxels.data(), m.Voxels.data(), m.Voxels.size() * sizeof(MeshVoxel)) == 0, "written and read");
		std::error_code ec;
		std::filesystem::remove(file, ec);
		FoliageSource wrong = crown;
		wrong.Mesh.Indices[5] = 1u << 30;
		FoliageSource flat = crown;
		for (glm::vec3& p : flat.Mesh.Positions) p = glm::vec3(1.0f);
		check(BuildVoxelClusters({}).Empty() && BuildVoxelClusters(Crown(10, 1.0f, 0.1f)).Empty() && BuildVoxelClusters(wrong).Empty() && BuildVoxelClusters(flat).Empty(), "nothing out of nothing, a few leaves, wrong indices or a point");
		printf("Mesh voxels: %d passed, %d failed\n", passed, failed);
		return failed;
	}

	static LunexTests::Registrar s_Registrar("MeshVoxels", Run);
}
