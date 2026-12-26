#include "../Suite.h"
#include "stpch.h"

#include "Renderer/Gas/GasGrid.h"
#include "Renderer/Gas/GasSolids.h"
#include "Scene/Components/GasComponents.h"

#include <entt.hpp>

#include <cstdio>
#include <vector>

// Gas domains: the grid a box gets, the voxels of the meshes in the way, and when a source feeds

namespace {

	using namespace Lunex;
	int s_Passed = 0, s_Failed = 0;
	void Check(bool ok, const char* what) {
		if (ok) { s_Passed++; return; }
		s_Failed++;
		std::printf("  FAIL %s\n", what);
	}

	int CountBits(const std::vector<uint32_t>& bits) {
		int n = 0;
		for (uint32_t word : bits) for (; word; word &= word - 1) n++;
		return n;
	}

	void Grids() {
		bool multiples = true, covers = true, within = true;
		for (const glm::vec3 size : { glm::vec3(1.0f), glm::vec3(10.0f, 9.0f, 10.0f), glm::vec3(0.0f), glm::vec3(-3.0f, 2.0f, 1.0f), glm::vec3(1000.0f, 0.5f, 3.0f), glm::vec3(1.8f, 2.8f, 1.8f) })
			for (const int resolution : { -5, 0, 1, 64, 144, 176, 512, 100000 }) {
				const GasGrid g = GasGrid::Fit(size, resolution);
				const glm::ivec3 v = g.Voxels();
				within = within && static_cast<int64_t>(v.x) * v.y * v.z <= GasGrid::kMaxVoxels;
				for (int a = 0; a < 3; a++) {
					multiples = multiples && g.Cells[a] > 0 && g.Cells[a] % GasGrid::kMultiple == 0 && v[a] % GasGrid::kBrick == 0;
					covers = covers && static_cast<float>(g.Cells[a]) * g.CellSize >= std::abs(size[a]) * 0.98f;
				}
			}
		Check(multiples, "whole bricks and pressure levels on every axis");
		Check(covers, "the grid covers its box");
		Check(within, "never more voxels than the limit");
		const GasGrid cube = GasGrid::Fit(glm::vec3(4.0f), 128);
		Check(cube.Voxels() == glm::ivec3(128) && std::abs(cube.CellSize - 0.0625f) < 1e-6f, "a cube gets the resolution asked for");
		Check(GasGrid::Fit(glm::vec3(4.0f), 128) == cube && !(GasGrid::Fit(glm::vec3(4.0f), 64) == cube), "the same box gives the same grid");
	}

	void Solids() {
		Check(TriangleTouchesCell({ 0.2f, 0.5f, 0.2f }, { 0.8f, 0.5f, 0.2f }, { 0.5f, 0.5f, 0.8f }, glm::ivec3(0)), "a triangle inside the cell");
		Check(!TriangleTouchesCell({ 0.2f, 1.5f, 0.2f }, { 0.8f, 1.5f, 0.2f }, { 0.5f, 1.5f, 0.8f }, glm::ivec3(0)), "a triangle of the cell above");
		// Its box contains the cell, its surface does not touch it
		Check(!TriangleTouchesCell({ 0.0f, 4.0f, 0.0f }, { 4.0f, 0.0f, 0.0f }, { 4.0f, 4.0f, 0.0f }, glm::ivec3(0)), "a diagonal that goes past the corner");

		const glm::ivec3 cells(40, 8, 8);
		std::vector<uint32_t> bits((40 * 8 * 8 + 31) / 32, 0u);
		AddSolidTriangle(bits, cells, { 0.0f, 3.5f, 0.0f }, { 40.0f, 3.5f, 0.0f }, { 40.0f, 3.5f, 8.0f });
		AddSolidTriangle(bits, cells, { 0.0f, 3.5f, 0.0f }, { 40.0f, 3.5f, 8.0f }, { 0.0f, 3.5f, 8.0f });
		bool layer = true;
		for (int z = 0; z < 8; z++) for (int y = 0; y < 8; y++) for (int x = 0; x < 40; x++) {
			const int i = (z * 8 + y) * 40 + x;
			layer = layer && ((bits[i >> 5] >> (i & 31) & 1u) != 0) == (y == 3);
		}
		Check(layer, "a floor is one layer of cells, without holes");
		const int before = CountBits(bits);
		AddSolidTriangle(bits, cells, { -9.0f, 1.0f, 1.0f }, { -5.0f, 1.0f, 1.0f }, { -5.0f, 2.0f, 3.0f });
		AddSolidTriangle(bits, cells, { 41.0f, 1.0f, 1.0f }, { 45.0f, 1.0f, 1.0f }, { 45.0f, 2.0f, 3.0f });
		Check(CountBits(bits) == before, "what is outside adds nothing");
		AddSolidTriangle(bits, cells, { -1e6f, 6.5f, -1e6f }, { 1e6f, 6.5f, -1e6f }, { 0.0f, 6.5f, 1e6f });
		Check(CountBits(bits) == before + 40 * 8, "a triangle far larger than the grid");
	}

	void Sources() {
		GasSourceComponent s;
		Check(s.IsFeeding(), "without a duration it always feeds");
		s.Duration = 0.5f; s.Delay = 1.0f;
		const auto at = [&](double age) { s.Age = age; return s.IsFeeding(); };
		Check(!at(0.9) && at(1.1) && !at(1.6) && !at(100.0), "once, after its delay");
		s.Repeat = 2.0f;
		Check(at(1.1) && !at(1.6) && at(3.1) && !at(3.6), "again on every repeat");
		s.Repeat = 0.1f;
		Check(at(1.1) && at(1.55) && at(9.0), "a repeat shorter than the duration never stops");
		s.Enabled = false;
		Check(!at(1.1), "switched off");

		GasDomainComponent domain;
		domain.State.Time = 12.0;
		const auto epoch = domain.State.Epoch;
		domain.Restart();
		Check(domain.State.Epoch != epoch, "a restart is seen by the renderer");
		// The registry moves the last domain to the place of one that is removed: its fire has to go on
		entt::registry registry;
		const auto first = registry.create(), second = registry.create();
		registry.emplace<GasDomainComponent>(first).State.Id = 1;
		auto& burning = registry.emplace<GasDomainComponent>(second);
		burning.State.Id = 2;
		burning.State.Epoch = 5;
		burning.State.Time = 3.0;
		registry.destroy(first);
		const auto& still = registry.get<GasDomainComponent>(second).State;
		Check(still.Id == 2 && still.Epoch == 5 && still.Time == 3.0, "removing a domain leaves the others burning");

		GasDomainComponent copy;
		copy.Resolution = 64;
		copy = domain;
		Check(copy.Resolution == domain.Resolution && copy.State.Time == 0.0, "a copy takes the settings and starts empty");
	}

	int Run() {
		Grids();
		Solids();
		Sources();
		std::printf("Gas: %d passed, %d failed\n", s_Passed, s_Failed);
		return s_Failed;
	}

	static LunexTests::Registrar s_Registrar("Gas", Run);

}
