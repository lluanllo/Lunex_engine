#include "stpch.h"
#include "ModelDetail.h"

#include "Core/JobSystem/JobSystem.h"
#include "Renderer/Lod/MeshClusters.h"
#include "Renderer/RenderOptions.h"
#include "Renderer/Lod/MeshLodSource.h"
#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		// Pixels that one meter covers one meter away: 1080 lines, 50 degrees
		constexpr float kPixelsPerMeter = 1080.0f / (2.0f * 0.46630766f);

		// Only the vertices its triangles use: the far levels are small
		Ref<Mesh> LevelOf(const Mesh& mesh, const MeshLods& lods, const MeshLods::Level& level) {
			const auto& vertices = mesh.GetVertices();
			std::vector<uint32_t> remap(vertices.size(), UINT32_MAX), indices, used;
			indices.reserve(level.Count);
			for (uint32_t i = level.First; i < level.First + level.Count; i++) {
				uint32_t& to = remap[lods.Indices[i]];
				if (to == UINT32_MAX) { to = static_cast<uint32_t>(used.size()); used.push_back(lods.Indices[i]); }
				indices.push_back(to);
			}
			const auto take = [&](const auto& from) {
				std::remove_cvref_t<decltype(from)> out;
				if (from.size() != vertices.size()) return out;
				out.reserve(used.size());
				for (uint32_t i : used) out.push_back(from[i]);
				return out;
			};
			auto result = CreateRef<Mesh>(take(vertices), indices, mesh.GetTextures());
			if (mesh.IsSkinned()) result->SetBoneData(take(mesh.GetBoneIDs()), take(mesh.GetBoneWeights()), take(mesh.GetBoneIDs2()), take(mesh.GetBoneWeights2()));
			return result;
		}
	}

	void ModelDetail::Start(const Ref<Model>& model) {
		Clear();
		if (!model) return;
		m_Model = model;
		m_Work = CreateRef<Work>();
		for (const Ref<Mesh>& mesh : model->GetMeshes()) {
			m_FullTriangles += mesh->GetIndices().size() / 3;
			m_Work->Sources.push_back(LodSourceOf(*mesh));
		}
		m_Triangles = m_FullTriangles;
		auto make = [work = m_Work] {
			for (const LodSource& source : work->Sources) {
				const size_t triangles = source.Indices.size() / 3;
				MeshLods lods;
				const size_t least = static_cast<size_t>(RenderOptions::Get().ClusterMinTriangles);
				if (triangles >= least && source.BoneIDs.empty()) lods = LodsOfClusters(BuildMeshClusters(source, least), triangles);
				else if (triangles >= kMinLodTriangles) lods = BuildMeshLods(source);
				work->Levels.push_back(std::move(lods));
			}
			work->Sources = {};
			work->Done = true;
		};
		if (JobSystem::IsInitialized()) JobSystem::Get().ScheduleIdle(std::move(make));
		else make();
	}

	Ref<Model> ModelDetail::At(float distance, float scale) {
		if (!IsReady()) return m_Model;
		const auto& meshes = m_Model->GetMeshes();
		std::vector<int> choice(meshes.size(), -1);
		for (size_t i = 0; i < meshes.size(); i++) {
			const auto& levels = m_Work->Levels[i].Levels;
			choice[i] = ChooseLod(levels.data(), static_cast<int>(levels.size()), scale, distance, kPixelsPerMeter, 1.0f);
		}
		if (m_Shown && choice == m_Choice) return m_Shown;

		std::vector<Ref<Mesh>> shown;
		m_Triangles = 0;
		for (size_t i = 0; i < meshes.size(); i++) {
			// The ones that did not change stay: they are on the GPU already
			if (m_Shown && choice[i] == m_Choice[i]) shown.push_back(m_Shown->GetMeshes()[i]);
			else shown.push_back(choice[i] < 0 ? meshes[i] : LevelOf(*meshes[i], m_Work->Levels[i], m_Work->Levels[i].Levels[choice[i]]));
			m_Triangles += shown.back()->GetIndices().size() / 3;
		}
		m_Choice = std::move(choice);
		m_Shown = Model::CreateFromMeshes(std::move(shown), m_Model->GetSubmeshMaterialIndices());
		m_Shown->SetSkeleton(m_Model->GetSkeleton());
		return m_Shown;
	}

	float ModelDetail::LastChange(float scale) const {
		float last = 0.0f;
		if (IsReady())
			for (const MeshLods& lods : m_Work->Levels)
				for (const auto& level : lods.Levels) last = std::max(last, level.Error * scale * kPixelsPerMeter);
		return last;
	}

}
