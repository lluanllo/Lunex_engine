#include "stpch.h"
#include "TerrainActions.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Project/Project.h"
#include "Terrain/TerrainBake.h"
#include "Terrain/TerrainPresets.h"
#include "Geometry/Asset/GeometryNodesAsset.h"

#include <filesystem>

namespace Lunex::TerrainActions {

	namespace {
		// Relative to the asset directory when inside it (scenes move with their project)
		std::string Stored(const std::filesystem::path& path) {
			std::error_code ec;
			const auto relative = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
			if (!ec && !relative.empty() && relative.native()[0] != '.') return relative.generic_string();
			return path.generic_string();
		}
	}

	Entity Create(Scene& scene, const std::string& name) {
		Entity e = scene.CreateEntity(name);
		e.AddComponent<TerrainComponent>();
		return e;
	}

	bool ApplyPreset(Entity terrain, const std::string& preset) {
		if (!terrain || !terrain.HasComponent<TerrainComponent>()) return false;
		if (!Project::GetActive()) { LNX_LOG_WARN("Terrain presets: open a project first (the preset's nodes are saved in it)"); return false; }
		const std::filesystem::path path = Project::GetActiveAssetDirectory() / "Terrains" / Terrain::Presets::FileName(preset);
		// Written once: changes made to it in the node editor stay
		if (!std::filesystem::exists(path) && !Terrain::Presets::Create(preset, path)) {
			LNX_LOG_WARN("Terrain presets: no preset named {0}", preset);
			return false;
		}
		auto& nodes = terrain.HasComponent<GeometryNodesComponent>() ? terrain.GetComponent<GeometryNodesComponent>() : terrain.AddComponent<GeometryNodesComponent>();
		nodes.GraphPath = Stored(path);
		nodes.Values.clear();
		nodes.Texts.clear();
		return true;
	}

	bool ApplyNodes(Entity terrain) {
		if (!terrain || !terrain.HasComponent<TerrainComponent>() || !terrain.HasComponent<GeometryNodesComponent>()) return false;
		const Ref<Model> result = terrain.GetComponent<GeometryNodesComponent>().State.Result;
		if (!result) { LNX_LOG_WARN("Apply: the geometry nodes have no result yet"); return false; }
		if (!Terrain::BakeModel(terrain.GetComponent<TerrainComponent>().Heights, *result)) {
			LNX_LOG_WARN("Apply: the result of the nodes does not cover the terrain");
			return false;
		}
		terrain.RemoveComponent<GeometryNodesComponent>();
		return true;
	}

	void SetResolution(Entity terrain, uint32_t resolution) {
		if (!terrain || !terrain.HasComponent<TerrainComponent>()) return;
		terrain.GetComponent<TerrainComponent>().Heights.Resample(resolution);
	}

}
