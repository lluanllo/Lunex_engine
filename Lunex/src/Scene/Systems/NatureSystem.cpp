#include "stpch.h"
#include "NatureSystem.h"

#include "Nature/Grown.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

namespace Lunex {

	namespace {
		// A mesh with nothing, while it grows
		const Ref<Model>& Nothing() {
			static const Ref<Model> model = CreateRef<Model>();
			return model;
		}
	}

	void NatureSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		m_First = true;
		if (m_Context->Registry) m_Context->Registry->on_destroy<NatureComponent>().connect<&NatureSystem::OnRemoved>(this);
	}

	void NatureSystem::OnDetach() {
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<NatureComponent>().disconnect<&NatureSystem::OnRemoved>(this);
		m_Context = nullptr;
	}

	// The component went away: the mesh is its own again
	void NatureSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		auto* mesh = registry.try_get<MeshComponent>(e);
		if (!mesh || !mesh->Generated) return;
		mesh->Generated = false;
		mesh->GeneratedMaterials.clear();
		if (mesh->Type != ModelType::FromFile) mesh->CreatePrimitive(mesh->Type);
	}

	PreloadStep NatureSystem::OnPreload() { return Show(false) ? PreloadStep::Waiting : PreloadStep::Done; }

	void NatureSystem::OnRuntimePrepare(SceneMode mode) { Show(true); }

	void NatureSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (m_First) Show(false);   // (all of them begin before the first one is waited for)
		Show(m_First);
		m_First = false;
	}

	bool NatureSystem::Show(bool wait) {
		if (!m_Context || !m_Context->Registry) return false;
		bool busy = false;
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<NatureComponent, MeshComponent>()) {
			// (geometry nodes over it take the mesh for themselves)
			auto& nature = registry.get<NatureComponent>(e);
			auto& mesh = registry.get<MeshComponent>(e);
			const Ref<Nature::Grown> grown = Nature::Garden::Get().Find(nature.Recipe, static_cast<uint32_t>(nature.Variation), wait, nature.Missing);
			const Ref<Model>& model = grown && grown->Shown ? grown->Shown : Nothing();
			busy |= !grown && !nature.Missing && !nature.Recipe.empty();
			if (grown == nature.Shown && mesh.MeshModel == model) continue;
			nature.Shown = grown;
			mesh.MeshModel = model;
			mesh.Generated = true;
			mesh.GeneratedMaterials = grown ? grown->Materials : std::vector<Ref<MaterialAsset>>();
		}
		return busy;
	}

}
