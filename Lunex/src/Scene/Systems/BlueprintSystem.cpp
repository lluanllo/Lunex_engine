#include "stpch.h"
#include "BlueprintSystem.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scripting/Blueprint/Blueprint.h"
#include "Scripting/Blueprint/BlueprintExec.h"
#include "Scripting/Runtime/PlayChanges.h"
#include "Project/Project.h"
#include "Log/Log.h"

namespace Lunex {


	void BlueprintSystem::OnRuntimeStart(SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		Scene* scene = m_Context->OwningScene;

		// Collect first: OnStart graphs may create entities
		std::vector<entt::entity> owners;
		auto view = m_Context->Registry->view<BlueprintComponent>();
		for (auto e : view)
			if (!view.get<BlueprintComponent>(e).BlueprintPath.empty()) owners.push_back(e);

		for (auto e : owners) {
			if (!m_Context->Registry->valid(e)) continue;
			auto& sc = m_Context->Registry->get<BlueprintComponent>(e);
			auto asset = Blueprint::BlueprintAsset::GetOrLoad(Project::ResolveAssetPath(sc.BlueprintPath));
			if (!asset) { LNX_LOG_WARN("Blueprint not found: {0}", sc.BlueprintPath); continue; }
			auto instance = std::make_shared<Blueprint::Instance>(asset);
			sc.Runtime = instance;
			instance->Start(scene, Entity{ e, scene });
		}
		m_Running = true;
	}

	void BlueprintSystem::OnRuntimeStop() {
		if (m_Context && m_Context->Registry) {
			auto view = m_Context->Registry->view<BlueprintComponent>();
			std::vector<std::pair<entt::entity, std::shared_ptr<Blueprint::Instance>>> running;
			for (auto e : view) if (view.get<BlueprintComponent>(e).Runtime) running.emplace_back(e, std::static_pointer_cast<Blueprint::Instance>(view.get<BlueprintComponent>(e).Runtime));
			for (auto& [e, instance] : running) if (m_Context->Registry->valid(e)) instance->Stop(m_Context->OwningScene, Entity{ e, m_Context->OwningScene });
			for (auto e : m_Context->Registry->view<BlueprintComponent>()) m_Context->Registry->get<BlueprintComponent>(e).Runtime.reset();
		}
		// What the blueprints changed outside the scene (fog, sky, project settings) goes back,
		// On End included
		if (m_Running) PlayChanges::Undo();
		m_Running = false;
	}

	void BlueprintSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Running || !IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		Scene* scene = m_Context->OwningScene;

		std::vector<std::pair<entt::entity, std::shared_ptr<Blueprint::Instance>>> running;
		auto view = m_Context->Registry->view<BlueprintComponent>();
		for (auto e : view) {
			auto& bc = view.get<BlueprintComponent>(e);
			if (bc.Runtime) running.emplace_back(e, std::static_pointer_cast<Blueprint::Instance>(bc.Runtime));
		}
		for (auto& [e, instance] : running) {
			if (!m_Context->Registry->valid(e)) continue;   // destroyed by another blueprint this frame
			instance->Update(scene, Entity{ e, scene }, static_cast<float>(ts));
		}

		// Entities spawned while playing
		std::vector<entt::entity> fresh;
		for (auto e : m_Context->Registry->view<BlueprintComponent>()) {
			const auto& bc = m_Context->Registry->get<BlueprintComponent>(e);
			if (!bc.Runtime && !bc.BlueprintPath.empty()) fresh.push_back(e);
		}
		for (auto e : fresh) {
			if (!m_Context->Registry->valid(e)) continue;
			auto& bc = m_Context->Registry->get<BlueprintComponent>(e);
			auto asset = Blueprint::BlueprintAsset::GetOrLoad(Project::ResolveAssetPath(bc.BlueprintPath));
			if (!asset) { LNX_LOG_WARN("Blueprint not found: {0}", bc.BlueprintPath); bc.BlueprintPath.clear(); continue; }
			auto instance = std::make_shared<Blueprint::Instance>(asset);
			bc.Runtime = instance;
			instance->Start(scene, Entity{ e, scene });
		}

		// Destroyed by blueprints: once nothing of them is running
		auto& destroy = Blueprint::Detail::PendingDestroy();
		std::function<void(Entity)> remove = [&](Entity e) {
			for (Entity child : scene->GetChildren(e)) remove(child);
			if (scene->IsEntityValid(e)) scene->DestroyEntity(e);
		};
		const std::vector<uint64_t> list = std::move(destroy);
		destroy.clear();
		for (uint64_t id : list) {
			Entity e = scene->GetEntityByUUID(UUID(id));
			if (!e) continue;
			if (e.HasComponent<BlueprintComponent>() && e.GetComponent<BlueprintComponent>().Runtime)
				std::static_pointer_cast<Blueprint::Instance>(e.GetComponent<BlueprintComponent>().Runtime)->Stop(scene, e);
			remove(e);
		}
	}

} // namespace Lunex
