#include "stpch.h"
#include "TerrainSystem.h"

#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"

namespace Lunex {

	void TerrainSystem::OnUpdate(Timestep, SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<TerrainComponent, MeshComponent>()) {
			auto& terrain = registry.get<TerrainComponent>(e);
			auto& mesh = registry.get<MeshComponent>(e);
			const bool rebuilt = terrain.Mesh.Update(terrain.Heights, terrain.Heights.TakeDirty());
			const Ref<Model>& model = terrain.Mesh.GetModel();
			// A new mesh always goes in (geometry nodes take it as their input and keep showing their
			// last result meanwhile); otherwise only when the mesh shows something else that nobody generated
			if (rebuilt || (!mesh.Generated && mesh.MeshModel != model)) {
				mesh.MeshModel = model;
				mesh.Generated = false;
			}
		}
	}

}
