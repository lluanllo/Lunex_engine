#pragma once

/**
 * @file GasGrid.h
 * @brief The voxels of a gas domain (no graphics API): two grids over the same box. Temperature, fuel and smoke have
 * twice the resolution of velocity and pressure, which are smooth and cost the most to solve.
 */

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Lunex {

	struct GasGrid {
		static constexpr int kLevels = 4;                 // of the pressure solver: each has half the cells of the one before
		static constexpr int kMultiple = 1 << (kLevels - 1);
		static constexpr int kBrick = 8;                  // fine voxels on a side; empty bricks are neither simulated nor drawn
		static constexpr int64_t kMaxVoxels = 6000000;    // of the fine grid

		glm::ivec3 Cells{ 0 };        // of velocity and pressure: multiples of kMultiple
		float CellSize = 0.0f;        // meters

		glm::ivec3 Voxels() const { return Cells * 2; }
		glm::ivec3 Bricks() const { return Voxels() / kBrick; }
		int BrickCount() const { const glm::ivec3 b = Bricks(); return b.x * b.y * b.z; }
		glm::ivec3 Level(int level) const { return glm::max(Cells >> level, glm::ivec3(1)); }
		bool operator==(const GasGrid& o) const { return Cells == o.Cells; }

		// Cubic voxels, `resolution` of them along the longest side; fewer when there would be too many
		static GasGrid Fit(const glm::vec3& size, int resolution) {
			GasGrid grid;
			const glm::vec3 s = glm::max(glm::abs(size), glm::vec3(0.01f));
			const float longest = std::max(s.x, std::max(s.y, s.z));
			for (int side = std::clamp(resolution / 2, 2 * kMultiple, 256) / kMultiple * kMultiple; ; side -= kMultiple) {
				grid.CellSize = longest / static_cast<float>(side);
				// (a little over a whole number of cells is not another row)
				for (int a = 0; a < 3; a++)
					grid.Cells[a] = std::max(static_cast<int>(std::ceil(s[a] / grid.CellSize / kMultiple - 0.01f)), 1) * kMultiple;
				const glm::ivec3 v = grid.Voxels();
				if (static_cast<int64_t>(v.x) * v.y * v.z <= kMaxVoxels || side <= 2 * kMultiple) return grid;
			}
		}
	};

}
