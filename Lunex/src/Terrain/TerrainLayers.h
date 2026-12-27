#pragma once

/**
 * @file TerrainLayers.h
 * @brief Sculpt layers, like those of ZBrush and of Unreal's landscape: what is sculpted while one is active is kept
 * apart, as how far each height moved, and can be weakened, hidden, emptied or thrown away later without touching the
 * rest. The heights of the terrain always hold the sum: everything that reads them knows nothing of layers.
 *
 * Offsets only add up, so the order of the layers does not matter.
 */

#include "Terrain/Heightfield.h"

#include <string>
#include <vector>

namespace Lunex::Terrain {

	struct SculptLayer {
		std::string Name;
		bool Visible = true;
		bool Locked = false;
		float Strength = 1.0f;          // -1 to 2: how much of it is in the heights
		std::vector<float> Offsets;     // per height, before Strength

		float Weight() const { return Visible ? Strength : 0.0f; }
	};

	struct TerrainLayers {
		static constexpr size_t kMost = 16;

		std::vector<SculptLayer> List;
		int Active = -1;                // -1: the ground under all of them

		SculptLayer* GetActive() { return Active >= 0 && Active < static_cast<int>(List.size()) ? &List[static_cast<size_t>(Active)] : nullptr; }
		// Why the active one cannot be sculpted (null: it can)
		const char* Problem();

		// Adds an empty one and makes it active; false when there are too many
		bool Add(const Heightfield& heights, const std::string& name = {});
		bool Duplicate(Heightfield& heights, int index);
		// Takes it away with what it did, or leaves that in the ground
		void Remove(Heightfield& heights, int index, bool keepItsShape);
		void Empty(Heightfield& heights, int index);
		void SetStrength(Heightfield& heights, int index, float strength);
		void SetVisible(Heightfield& heights, int index, bool visible);

		// What a stroke did goes to the active layer: heights now less those of before, inside `changed`
		void Record(const Heightfield& heights, const std::vector<float>& before, const SampleRect& changed);
		// To another number of samples per side (the heights were already moved)
		void Resample(int from, int to);
		void Clear() { List.clear(); Active = -1; }

	private:
		void Weigh(Heightfield& heights, SculptLayer& layer, float by);
	};

}
