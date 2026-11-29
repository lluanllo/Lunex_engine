#include "stpch.h"
#include "BlueprintSystem.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scripting/Blueprint/Blueprint.h"
#include "Scripting/Blueprint/BlueprintExec.h"
#include "Physics/PhysicsCore.h"
#include "Physics/BulletPhysics.h"
#include "Project/Project.h"
#include "Log/Log.h"

namespace Lunex {

	namespace {
		std::filesystem::path Resolve(const std::string& stored) {
			std::filesystem::path p(stored);
			if (p.is_relative() && Project::GetActive()) p = Project::GetActiveAssetDirectory() / p;
			return p;
		}
	}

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
			auto asset = Blueprint::BlueprintAsset::GetOrLoad(Resolve(sc.BlueprintPath));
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
		UpdateCollisions();

		// Entities spawned while playing
		std::vector<entt::entity> fresh;
		for (auto e : m_Context->Registry->view<BlueprintComponent>()) {
			const auto& bc = m_Context->Registry->get<BlueprintComponent>(e);
			if (!bc.Runtime && !bc.BlueprintPath.empty()) fresh.push_back(e);
		}
		for (auto e : fresh) {
			if (!m_Context->Registry->valid(e)) continue;
			auto& bc = m_Context->Registry->get<BlueprintComponent>(e);
			auto asset = Blueprint::BlueprintAsset::GetOrLoad(Resolve(bc.BlueprintPath));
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

	// Contacts that start and end, for the blueprints that ask for them
	void BlueprintSystem::UpdateCollisions() {
		auto& registry = *m_Context->Registry;
		Scene* scene = m_Context->OwningScene;
		bool wanted = false;
		for (auto e : registry.view<BlueprintComponent>())
			if (auto& bc = registry.get<BlueprintComponent>(e); bc.Runtime && std::static_pointer_cast<Blueprint::Instance>(bc.Runtime)->UsesCollisions()) { wanted = true; break; }
		if (!wanted) { m_Contacts.clear(); return; }
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		if (!world || !world->GetDynamicsWorld()) return;

		std::map<std::pair<uint32_t, uint32_t>, Contact> now;
		btDispatcher* dispatcher = world->GetDynamicsWorld()->getDispatcher();
		for (int i = 0; i < dispatcher->getNumManifolds(); i++) {
			const btPersistentManifold* m = dispatcher->getManifoldByIndexInternal(i);
			for (int c = 0; c < m->getNumContacts(); c++) {
				const btManifoldPoint& p = m->getContactPoint(c);
				if (p.getDistance() > 0.02f) continue;
				const uint32_t a = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(m->getBody0()->getUserPointer()));
				const uint32_t b = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(m->getBody1()->getUserPointer()));
				const btVector3& w = p.getPositionWorldOnB();
				const btVector3& n = p.m_normalWorldOnB;
				now[{ a, b }] = { glm::vec3(w.x(), w.y(), w.z()), glm::vec3(n.x(), n.y(), n.z()) };
				break;
			}
		}
		auto fire = [&](uint32_t selfID, uint32_t otherID, bool begin, const Contact& c, float sign) {
			const entt::entity self = static_cast<entt::entity>(selfID), other = static_cast<entt::entity>(otherID);
			if (!registry.valid(self) || !registry.all_of<BlueprintComponent>(self)) return;
			auto instance = std::static_pointer_cast<Blueprint::Instance>(registry.get<BlueprintComponent>(self).Runtime);
			if (instance && instance->UsesCollisions())
				instance->FireCollision(scene, Entity{ self, scene }, registry.valid(other) ? Entity{ other, scene } : Entity{}, begin, c.Point, c.Normal * sign);
		};
		const auto before = std::move(m_Contacts);
		m_Contacts = now;
		for (const auto& [pair, c] : now) if (!before.count(pair)) { fire(pair.first, pair.second, true, c, 1.0f); fire(pair.second, pair.first, true, c, -1.0f); }
		for (const auto& [pair, c] : before) if (!now.count(pair)) { fire(pair.first, pair.second, false, c, 1.0f); fire(pair.second, pair.first, false, c, -1.0f); }
	}

} // namespace Lunex
