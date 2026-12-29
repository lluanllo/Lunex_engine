#include "stpch.h"
#include "Solid.h"

#include "Project/Project.h"
#include "Renderer/Lod/MeshLods.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components/MeshComponents.h"

#include <cfloat>
#include <filesystem>
#include <unordered_map>

namespace Lunex::Nature {

	std::shared_ptr<const Solid> OpenSolid(const std::string& path) {
		if (path.empty()) return nullptr;
		const std::filesystem::path file = Project::ResolveAssetPath(path);
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(file, ec);
		if (ec) return nullptr;
		static std::unordered_map<std::string, std::filesystem::file_time_type> times;   // when the file of each one was read
		if (const auto found = times.find(path); found != times.end() && found->second == time) return FindSolid(path);
		// (as an entity would take it, materials and all)
		MeshComponent mesh;
		mesh.SetMeshAsset(file);
		std::shared_ptr<Solid> solid;
		if (mesh.IsValid()) {
			solid = std::make_shared<Solid>();
			solid->Min = glm::vec3(FLT_MAX); solid->Max = glm::vec3(-FLT_MAX);
			const auto& meshes = mesh.MeshModel->GetMeshes();
			const auto& slots = mesh.MeshModel->GetSubmeshMaterialIndices();
			const auto& materials = mesh.SubmeshMaterials();
			for (size_t i = 0; i < meshes.size(); i++) {
				if (meshes[i]->GetVertices().empty() || meshes[i]->GetIndices().empty()) continue;
				Solid::Slot slot;
				slot.Vertices = meshes[i]->GetVertices();
				slot.Levels.push_back(meshes[i]->GetIndices());
				const size_t of = i < slots.size() ? slots[i] : i;
				if (of < materials.size()) slot.Material = materials[of];
				for (const Vertex& v : slot.Vertices) { solid->Min = glm::min(solid->Min, v.Position); solid->Max = glm::max(solid->Max, v.Position); }
				solid->Triangles += slot.Levels.front().size() / 3;
				if (slot.Levels.front().size() / 3 > 200) {
					LodSource source;
					for (const Vertex& v : slot.Vertices) { source.Positions.push_back(v.Position); source.Normals.push_back(v.Normal); source.UVs.push_back(v.TexCoords); }
					source.Indices = slot.Levels.front();
					const MeshLods lods = BuildMeshLods(source);
					for (const MeshLods::Level& level : lods.Levels) slot.Levels.emplace_back(lods.Indices.begin() + level.First, lods.Indices.begin() + level.First + level.Count);
				}
				solid->Slots.push_back(std::move(slot));
			}
			if (solid->Slots.empty()) solid = nullptr;
		}
		times[path] = time;
		KeepSolid(path, solid);
		return solid;
	}

}
