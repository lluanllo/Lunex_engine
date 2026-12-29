#include "stpch.h"
#include "TerrainLayers.h"
#include "TerrainMask.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Terrain {

	const char* TerrainLayers::Problem() {
		const SculptLayer* layer = GetActive();
		if (!layer) return nullptr;
		if (layer->Locked) return "The active layer is locked";
		if (!layer->Visible) return "The active layer is hidden";
		if (std::abs(layer->Strength) < 0.01f) return "The active layer has no strength";
		return nullptr;
	}

	bool TerrainLayers::Add(const Heightfield& heights, const std::string& name) {
		if (List.size() >= kMost) return false;
		SculptLayer layer;
		layer.Name = name.empty() ? "Layer " + std::to_string(List.size() + 1) : name;
		layer.Offsets.assign(heights.GetHeights().size(), 0.0f);
		List.push_back(std::move(layer));
		Active = static_cast<int>(List.size()) - 1;
		return true;
	}

	bool TerrainLayers::Duplicate(Heightfield& heights, int index) {
		if (List.size() >= kMost || index < 0 || index >= static_cast<int>(List.size())) return false;
		SculptLayer copy = List[static_cast<size_t>(index)];
		copy.Name += " copy";
		copy.Locked = false;
		List.push_back(std::move(copy));
		Active = static_cast<int>(List.size()) - 1;
		Weigh(heights, List.back(), List.back().Weight());
		return true;
	}

	void TerrainLayers::Remove(Heightfield& heights, int index, bool keepItsShape) {
		if (index < 0 || index >= static_cast<int>(List.size())) return;
		if (!keepItsShape) Weigh(heights, List[static_cast<size_t>(index)], -List[static_cast<size_t>(index)].Weight());
		List.erase(List.begin() + index);
		if (Active == index) Active = -1;
		else if (Active > index) Active--;
	}

	void TerrainLayers::Empty(Heightfield& heights, int index) {
		if (index < 0 || index >= static_cast<int>(List.size())) return;
		SculptLayer& layer = List[static_cast<size_t>(index)];
		Weigh(heights, layer, -layer.Weight());
		std::fill(layer.Offsets.begin(), layer.Offsets.end(), 0.0f);
	}

	void TerrainLayers::SetStrength(Heightfield& heights, int index, float strength) {
		if (index < 0 || index >= static_cast<int>(List.size())) return;
		SculptLayer& layer = List[static_cast<size_t>(index)];
		const float before = layer.Weight();
		layer.Strength = std::clamp(strength, -1.0f, 2.0f);
		Weigh(heights, layer, layer.Weight() - before);
	}

	void TerrainLayers::SetVisible(Heightfield& heights, int index, bool visible) {
		if (index < 0 || index >= static_cast<int>(List.size())) return;
		SculptLayer& layer = List[static_cast<size_t>(index)];
		const float before = layer.Weight();
		layer.Visible = visible;
		Weigh(heights, layer, layer.Weight() - before);
	}

	void TerrainLayers::Weigh(Heightfield& heights, SculptLayer& layer, float by) {
		if (by == 0.0f || layer.Offsets.size() != heights.GetHeights().size()) return;
		const int n = static_cast<int>(heights.GetResolution());
		SampleRect changed;
		for (int z = 0; z < n; z++)
			for (int x = 0; x < n; x++) {
				const float offset = layer.Offsets[heights.Index(x, z)];
				if (offset == 0.0f) continue;
				heights.Set(x, z, heights.At(x, z) + offset * by);
				changed.Include({ { x, z }, { x, z } });
			}
		if (!changed.IsEmpty()) heights.MarkDirty(changed);
	}

	void TerrainLayers::Record(const Heightfield& heights, const std::vector<float>& before, const SampleRect& changed) {
		SculptLayer* layer = GetActive();
		if (!layer || Problem() || changed.IsEmpty() || before.size() != heights.GetHeights().size()) return;
		if (layer->Offsets.size() != before.size()) layer->Offsets.assign(before.size(), 0.0f);
		const float inverse = 1.0f / layer->Strength;
		for (int z = changed.Min.y; z <= changed.Max.y; z++)
			for (int x = changed.Min.x; x <= changed.Max.x; x++) {
				const size_t i = heights.Index(x, z);
				layer->Offsets[i] += (heights.GetHeights()[i] - before[i]) * inverse;
			}
	}

	void TerrainLayers::Resample(int from, int to) {
		for (SculptLayer& layer : List) {
			layer.Offsets = ResampleGrid(layer.Offsets, from, to);
			if (layer.Offsets.empty()) layer.Offsets.assign(static_cast<size_t>(to) * to, 0.0f);
		}
	}

}
