#include "stpch.h"
#include "NatureSystem.h"

#include "Nature/Grown.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/ForceFieldSystem.h"

#include <cmath>

namespace Lunex {

	namespace {
		// A mesh with nothing, while it grows
		const Ref<Model>& Nothing() {
			static const Ref<Model> model = CreateRef<Model>();
			return model;
		}

		// There is always a breeze, m/s
		constexpr glm::vec3 kBreeze{ 1.7f, 0.0f, 0.9f };
	}

	void NatureSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		m_First = true;
		if (m_Context->Registry) m_Context->Registry->on_destroy<NatureComponent>().connect<&NatureSystem::OnRemoved>(this);
	}

	void NatureSystem::OnDetach() {
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<NatureComponent>().disconnect<&NatureSystem::OnRemoved>(this);
		m_Context = nullptr;
		m_Airs.clear();
	}

	// The component went away: the mesh is its own again
	void NatureSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		m_Airs.erase(e);
		auto* mesh = registry.try_get<MeshComponent>(e);
		if (!mesh || !mesh->Generated) return;
		mesh->Generated = false;
		mesh->Wind = nullptr;
		mesh->GeneratedMaterials.clear();
		if (mesh->Type != ModelType::FromFile) mesh->CreatePrimitive(mesh->Type);
	}

	PreloadStep NatureSystem::OnPreload() { return Show(false) ? PreloadStep::Waiting : PreloadStep::Done; }

	void NatureSystem::OnRuntimePrepare(SceneMode mode) { Show(true); }

	void NatureSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (m_First) Show(false);   // (all of them begin before the first one is waited for)
		Show(m_First);
		m_First = false;
		Blow(mode == SceneMode::Paused ? 0.0f : static_cast<float>(ts));
	}

	void NatureSystem::Blow(float dt) {
		if (!m_Context || !m_Context->Registry || !m_Context->OwningScene) return;
		Scene& scene = *m_Context->OwningScene;
		// (its sines repeat late enough: a float keeps the milliseconds of some hours)
		m_Time = std::fmod(m_Time + dt, 7200.0);
		const float time = static_cast<float>(m_Time);
		const auto step = [&](std::shared_ptr<Air>& air, const glm::vec3& speed) {
			if (!air) air = std::make_shared<Air>(1, glm::mat4(0.0f)), (*air)[0][0] = glm::vec4(speed, time);
			(*air)[0][1] = (*air)[0][0];
			(*air)[0][0] = glm::vec4(speed, time);
		};
		step(m_Breeze, kBreeze);
		const ForceFields fields = ForceFieldSystem::Gather(scene, ForceField::Plants);
		const auto blow = [&](entt::entity e, const auto& nature, MeshComponent& mesh) {
			if (!nature.Shown || !nature.Shown->Sways || nature.Wind <= 0.0f || mesh.MeshModel != nature.Shown->Shown) { mesh.Wind = nullptr; return; }
			glm::vec3 speed = kBreeze;
			if (!fields.Empty()) {
				const glm::mat4 world = scene.GetWorldTransform(Entity{ e, &scene });
				const FieldEffect effect = fields.At(glm::vec3(world * glm::vec4(0.5f * (nature.Shown->Min + nature.Shown->Max), 1.0f)));
				// (what pushes leans it as the air does; thick air holds it)
				speed = (glm::mix(kBreeze, effect.Air, glm::clamp(effect.Blow, 0.0f, 1.0f)) + effect.Push) / (1.0f + effect.Thick);
			}
			speed *= nature.Wind;
			if (speed == kBreeze) { mesh.Wind = m_Breeze; m_Airs.erase(e); return; }
			std::shared_ptr<Air>& own = m_Airs[e];
			step(own, speed);
			mesh.Wind = own;
		};
		for (auto [e, nature, mesh] : m_Context->Registry->view<NatureComponent, MeshComponent>().each()) blow(e, nature, mesh);
		for (auto [e, hair, mesh] : m_Context->Registry->view<HairComponent, MeshComponent>().each()) blow(e, hair, mesh);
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
			const auto* nodes = registry.try_get<GeometryNodesComponent>(e);
			const bool taken = nodes && nodes->State.Result && mesh.MeshModel == nodes->State.Result;
			if (grown == nature.Shown && (mesh.MeshModel == model || taken)) continue;
			nature.Shown = grown;
			mesh.MeshModel = model;
			mesh.Generated = true;
			mesh.GeneratedMaterials = grown ? grown->Materials : std::vector<Ref<MaterialAsset>>();
		}
		return busy;
	}

}
