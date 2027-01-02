// Clusters with levels (MeshClusters): any cut has no holes and is where its error says, and it survives its file
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Lod/MeshClusters.h"
#include "Renderer/Shadows/ShadowReach.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <random>

namespace Suite_MeshCluster {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	// Radius 1 with hills, from the faces of a cube. Closed by position, with a seam of the UVs at each edge of the cube
	LodSource Rock(uint32_t n, float hills) {
		LodSource s;
		for (int face = 0; face < 6; face++) {
			const uint32_t first = static_cast<uint32_t>(s.Positions.size());
			const int axis = face / 2;
			const float side = face % 2 ? -1.0f : 1.0f;
			for (uint32_t y = 0; y <= n; y++) for (uint32_t x = 0; x <= n; x++) {
				glm::vec3 p(0.0f);
				p[axis] = side;
				p[(axis + 1) % 3] = (static_cast<float>(x) / n * 2.0f - 1.0f) * side;
				p[(axis + 2) % 3] = static_cast<float>(y) / n * 2.0f - 1.0f;
				const glm::vec3 d = glm::normalize(p);
				s.Positions.push_back(d * (1.0f + hills * std::sin(d.x * 9.0f) * std::sin(d.y * 11.0f + 1.0f) * std::sin(d.z * 7.0f)));
				s.Normals.push_back(d);
				s.UVs.push_back({ (static_cast<float>(x) / n + static_cast<float>(face)) / 6.0f, static_cast<float>(y) / n });
			}
			for (uint32_t y = 0; y < n; y++) for (uint32_t x = 0; x < n; x++) {
				const uint32_t a = first + y * (n + 1) + x, b = a + 1, c = a + n + 1, d = c + 1;
				s.Indices.insert(s.Indices.end(), { a, b, d, a, d, c });
			}
		}
		return s;
	}

	std::vector<uint32_t> Cut(const MeshClusters& m, const glm::vec3& eye, float pixelsPerUnit, float maxPixels) {
		std::vector<uint32_t> out;
		for (const MeshCluster& c : m.Clusters)
			if (DrawsCluster(c, eye, pixelsPerUnit, maxPixels)) out.insert(out.end(), m.Indices.begin() + c.FirstIndex, m.Indices.begin() + c.FirstIndex + c.IndexCount);
		return out;
	}

	// How many edges are not between two triangles, by position
	size_t OpenEdges(const LodSource& s, const std::vector<uint32_t>& indices) {
		using Point = std::array<int, 3>;
		const auto key = [&](uint32_t v) { const glm::vec3 p = glm::round(s.Positions[v] * 1e5f); return Point{ static_cast<int>(p.x), static_cast<int>(p.y), static_cast<int>(p.z) }; };
		std::map<std::pair<Point, Point>, int> edges;
		for (size_t i = 0; i + 2 < indices.size(); i += 3) for (int c = 0; c < 3; c++) {
			const Point a = key(indices[i + c]), b = key(indices[i + (c + 1) % 3]);
			if (a == b) continue;
			edges[{ a, b }]++;
			edges[{ b, a }]--;
		}
		return static_cast<size_t>(std::count_if(edges.begin(), edges.end(), [](const auto& e) { return e.second != 0; }));
	}

	// What throws a shadow into what a camera sees is inside the planes, whatever way both look
	static bool ShadowsReach(int& outside) {
		std::mt19937 random(5);
		std::uniform_real_distribution<float> u(-1.0f, 1.0f);
		const auto way = [&] { glm::vec3 p; do p = { u(random), u(random), u(random) }; while (glm::dot(p, p) > 1.0f || glm::dot(p, p) < 0.05f); return glm::normalize(p); };
		bool all = true;
		// (the first ones with the light along an axis, an edge or a side of the volume, and nearly so)
		const glm::vec3 axes[] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { -1, 0, 0 } };
		for (int t = 0; t < 400; t++) {
			const glm::vec3 eye = glm::vec3(u(random), u(random), u(random)) * (t < 200 ? 100.0f : 20.0f), forward = t < 200 ? axes[t % 6] : way();
			const glm::vec3 light = t < 200 ? glm::normalize(axes[(t / 6) % 6] + way() * (t % 3 ? t % 3 == 1 ? 1e-7f : 1e-4f : 0.0f)) : way();
			const glm::mat4 seen = glm::perspective(1.0f, 1.8f, 0.5f, 30.0f) * glm::lookAt(eye, eye + forward, std::abs(forward.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0));
			const glm::mat4 back = glm::inverse(seen);
			const auto at = [&](float x, float y, float z) { const glm::vec4 p = back * glm::vec4(x, y, z, 1.0f); return glm::vec3(p) / p.w; };
			glm::vec3 corners[8];
			for (int k = 0; k < 4; k++) { corners[2 * k] = at(k & 1 ? 1.0f : -1.0f, k & 2 ? 1.0f : -1.0f, -1.0f); corners[2 * k + 1] = at(k & 1 ? 1.0f : -1.0f, k & 2 ? 1.0f : -1.0f, 1.0f); }
			glm::vec4 planes[kMostReachPlanes];
			const int count = ReachOfShadows(corners, light, 0.01f, planes);
			all &= count >= 4;
			const auto inside = [&](const glm::vec3& p) { for (int i = 0; i < count; i++) if (glm::dot(glm::vec3(planes[i]), p) + planes[i].w < 0.0f) return false; return true; };
			for (int k = 0; k < 50; k++) {
				const glm::vec3 p = at(u(random), u(random), u(random));
				all &= inside(p) && inside(p + light * (50.0f + 50.0f * u(random)));
				// (and most of what is around the eye is not)
				outside += !inside(eye + way() * 25.0f);
			}
		}
		return all;
	}

	static int Run() {
		{
			int outside = 0;
			Check(ShadowsReach(outside), "what throws a shadow into what is seen is not left out");
			Check(outside > 20000 / 2, "most of what is around the eye is");
		}
		{
			const LodSource rock = Rock(64, 0.08f);
			const MeshClusters m = BuildMeshClusters(rock);
			Check(!m.Empty() && m.Levels > 3, "a rock of 49,152 triangles has several levels");
			size_t finest = 0;
			bool sizes = true, grows = true, inRange = true;
			for (const MeshCluster& c : m.Clusters) {
				if (c.OwnError == 0.0f) finest += c.IndexCount;
				sizes &= c.IndexCount > 0 && c.IndexCount <= kClusterTriangles * 3 && c.IndexCount % 3 == 0 && c.FirstIndex + c.IndexCount <= m.Indices.size();
				grows &= c.CoarserError >= c.OwnError;
			}
			for (uint32_t i : m.Indices) inRange &= i < rock.Positions.size();
			Check(finest == rock.Indices.size(), "the finest clusters are the mesh");
			Check(sizes && inRange, "clusters of 128 triangles at most, of the vertices of the mesh");
			Check(grows, "what replaces a cluster has more error than it");
			Check(OpenEdges(rock, rock.Indices) == 0, "(the rock is closed)");

			size_t before = SIZE_MAX;
			bool closed = true, fewer = true, near = true, notMore = true;
			for (float away : { 1.2f, 2.0f, 4.0f, 9.0f, 30.0f, 200.0f }) {
				const std::vector<uint32_t> cut = Cut(m, { away, 0.3f, 0.2f }, 1000.0f, 1.0f);
				closed &= !cut.empty() && OpenEdges(rock, cut) == 0;
				fewer &= cut.size() <= before;
				before = cut.size();
				// How far its corners are from the rock is nothing (they are its vertices): the middles of its triangles
				float furthest = 0.0f;
				for (size_t i = 0; i + 2 < cut.size(); i += 3) {
					const glm::vec3 p = (rock.Positions[cut[i]] + rock.Positions[cut[i + 1]] + rock.Positions[cut[i + 2]]) / 3.0f, d = glm::normalize(p);
					const float real = 1.0f + 0.08f * std::sin(d.x * 9.0f) * std::sin(d.y * 11.0f + 1.0f) * std::sin(d.z * 7.0f);
					furthest = std::max(furthest, std::abs(glm::length(p) - real));
				}
				near &= furthest < 0.01f + 6.0f * away / 1000.0f;
				printf("  from %.1f: %zu triangles, open edges %zu, furthest %.4f\n", away, cut.size() / 3, OpenEdges(rock, cut), furthest);
			}
			Check(closed, "no cut has holes");
			Check(fewer && before < 3000, "the farther, the fewer triangles");
			Check(near, "it is where the mesh is");
			Check(notMore && m.FinestCount * kClusterTriangles * 3 >= finest, "how many a cut can have");

			// What the CPU leaves out is never drawn, and there is room for what is
			const ClusterRuns runs = RunsOfClusters(m);
			const glm::mat4 model = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), { 3.0f, -1.0f, 2.0f }), 0.7f, glm::normalize(glm::vec3(1, 2, 3))), glm::vec3(2.5f));
			bool kept = true, room = true, useful = false;
			for (float away : { 1.02f, 1.5f, 3.0f, 8.0f, 25.0f, 90.0f, 500.0f }) for (int ortho = 0; ortho < 2; ortho++) {
				ClusterView view;
				view.Orthographic = ortho == 1;
				view.Eye = glm::vec3(model * glm::vec4(0.0f, 0.0f, away, 1.0f));
				view.PixelsPerUnit = ortho ? 900.0f / away : 900.0f;
				size_t drawn = 0, tested = 0;
				std::vector<uint32_t> picked;
				const uint32_t most = RunsInView(runs, model, 2.5f, view, picked);
				for (uint32_t r = 0; r < runs.Runs.size(); r++) {
					const ClusterRun& run = runs.Runs[r];
					const bool may = std::find(picked.begin(), picked.end(), r) != picked.end();
					tested += may ? run.Count : 0;
					for (uint32_t i = 0; i < run.Count; i++) {
						MeshCluster c = m.Clusters[run.First + i];   // (as the GPU sees it: in the world)
						for (glm::vec4* sphere : { &c.Own, &c.Coarser }) *sphere = glm::vec4(glm::vec3(model * glm::vec4(glm::vec3(*sphere), 1.0f)), sphere->w * 2.5f);
						c.OwnError *= 2.5f;
						if (c.CoarserError < FLT_MAX) c.CoarserError *= 2.5f;
						if (!DrawsCluster(c, view.Eye, view.PixelsPerUnit, view.MaxPixels, view.Orthographic)) continue;
						drawn++;
						kept &= may;
					}
				}
				room &= drawn > 0 && drawn <= most;
				useful |= tested * 4 < m.Clusters.size();
				printf("  %s %.1f: %zu drawn, room for %u, %zu tested of %zu\n", ortho ? "flat" : "from", away, drawn, most, tested, m.Clusters.size());
			}
			Check(kept, "no cluster that is drawn is in a run left out");
			Check(room, "there is room for all that is drawn");
			Check(useful, "and most are left out from far away");
			ClusterView aside;
			aside.Planes[0] = { 1.0f, 0.0f, 0.0f, -20.0f };
			aside.PlaneCount = 1;
			std::vector<uint32_t> none, half;
			Check(RunsInView(runs, model, 2.5f, aside, none) == 0 && none.empty(), "nothing out of the view");
			aside.Planes[0].w = -3.0f;
			aside.Orthographic = true;
			aside.MaxPixels = 1e-5f;
			RunsInView(runs, model, 2.5f, aside, half);
			Check(!half.empty() && half.size() < runs.Runs.size(), "and a part, of what is cut by its edge");

			const MeshLods lods = LodsOfClusters(m, rock.Indices.size() / 3);
			bool good = lods.Levels.size() >= 2;
			for (const auto& level : lods.Levels) {
				const std::vector<uint32_t> part(lods.Indices.begin() + level.First, lods.Indices.begin() + level.First + level.Count);
				good &= OpenEdges(rock, part) == 0;
			}
			Check(good, "discrete levels out of the same clusters, without holes");

			const std::filesystem::path file = std::filesystem::temp_directory_path() / "lunex_cluster_test" / "rock.lcl";
			MeshClusters back;
			Check(SaveMeshClusters(file, m) && LoadMeshClusters(file, back), "written and read");
			Check(back.Indices == m.Indices && back.Clusters.size() == m.Clusters.size() && back.FinestCount == m.FinestCount
				&& std::memcmp(back.Clusters.data(), m.Clusters.data(), m.Clusters.size() * sizeof(MeshCluster)) == 0, "the same");
			{
				const auto now = std::filesystem::file_time_type::clock::now();
				const uint64_t size = std::filesystem::file_size(file);
				for (int i = 0; i < 4; i++) {
					const auto copy = file.parent_path() / ("old" + std::to_string(i) + ".lcl");
					std::filesystem::copy_file(file, copy, std::filesystem::copy_options::overwrite_existing);
					std::filesystem::last_write_time(copy, now - std::chrono::hours(10 - i));
				}
				Check(TrimMeshClusters(file.parent_path(), size * 5) == 0, "a cache that fits stays");
				Check(TrimMeshClusters(file.parent_path(), size * 2) == 3 && std::filesystem::exists(file) && std::filesystem::exists(file.parent_path() / "old3.lcl"), "the oldest files go first");
			}
			std::filesystem::resize_file(file, std::filesystem::file_size(file) - 8);
			Check(!LoadMeshClusters(file, back) && back.Empty(), "a file cut short is not read");
			Check(!LoadMeshClusters(file.parent_path() / "none.lcl", back), "nor one that is not there");
			std::error_code ec;
			std::filesystem::remove_all(file.parent_path(), ec);
		}
		{
			LodSource small = Rock(8, 0.0f), wrong = Rock(64, 0.0f), bare = Rock(64, 0.05f);
			wrong.Indices[7] = 1u << 30;
			bare.Normals.clear();
			bare.UVs.clear();
			Check(BuildMeshClusters(small).Empty() && BuildMeshClusters(wrong).Empty() && BuildMeshClusters({}).Empty(), "nothing out of a small mesh, a wrong one or none");
			Check(!BuildMeshClusters(bare).Empty(), "without normals nor UVs");
		}
		{
			const LodSource rock = Rock(290, 0.05f);
			const auto start = std::chrono::steady_clock::now();
			const MeshClusters m = BuildMeshClusters(rock);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			const size_t near_ = Cut(m, { 1.6f, 0.0f, 0.0f }, 1000.0f, 1.0f).size() / 3, far_ = Cut(m, { 20.0f, 0.0f, 0.0f }, 1000.0f, 1.0f).size() / 3;
			printf("  %zu triangles: %.0f ms, %zu clusters in %d levels, %.1f MB; near %zu, far %zu\n", rock.Indices.size() / 3, ms, m.Clusters.size(), m.Levels,
				(m.Clusters.size() * sizeof(MeshCluster) + m.Indices.size() * 4) / 1048576.0, near_, far_);
			Check(far_ * 20 < rock.Indices.size() / 3, "a million triangles far away are a few");
		}
		printf("MeshCluster: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("MeshCluster", Run);
}
