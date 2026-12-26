#include "stpch.h"
#include "GameplaySystem.h"

#include "Gameplay/DebugDraw.h"
#include "Gameplay/GameEvents.h"
#include "Gameplay/Interaction.h"
#include "Physics/Physics.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scripting/Blueprint/Blueprint.h"

namespace Lunex {

	void GameplaySystem::OnRuntimeStart(SceneMode mode) {
		if (!IsActiveInMode(mode)) return;
		m_Contacts.clear();
		GameEvents::Clear();
		DebugDraw::Clear();
		m_Running = true;
	}

	void GameplaySystem::OnRuntimeStop() {
		if (!m_Running) return;
		m_Running = false;
		m_Contacts.clear();
		GameEvents::Clear();
		DebugDraw::Clear();
		Interaction::Reset();
	}

	void GameplaySystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Running || !IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		GameEvents::NewFrame();
		UpdateContacts();
		Interaction::Update(*m_Context->OwningScene, static_cast<float>(ts));
	}

	bool GameplaySystem::Listens(entt::entity e) const {
		const auto& registry = *m_Context->Registry;
		if (!registry.valid(e)) return false;
		if (registry.all_of<ScriptComponent>(e)) return true;
		const auto* blueprint = registry.try_get<BlueprintComponent>(e);
		return blueprint && blueprint->Runtime && std::static_pointer_cast<Blueprint::Instance>(blueprint->Runtime)->UsesCollisions();
	}

	void GameplaySystem::UpdateContacts() {
		auto& registry = *m_Context->Registry;
		Scene* scene = m_Context->OwningScene;
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		if (!world || !world->GetDynamicsWorld()) return;

		std::map<std::pair<uint32_t, uint32_t>, Contact> now;
		if (const auto* soft = scene->GetSystem<SoftBodySystem>())
			for (const auto& touch : soft->Contacts()) {
				if (touch.Of == touch.Other || (!Listens(touch.Of) && !Listens(touch.Other))) continue;
				const uint32_t of = entt::to_integral(touch.Of), other = entt::to_integral(touch.Other);
				now.try_emplace({ std::min(of, other), std::max(of, other) }, Contact{ touch.Point, touch.Normal * (of > other ? -1.0f : 1.0f), false });
			}
		btDispatcher* dispatcher = world->GetDynamicsWorld()->getDispatcher();
		for (int i = 0; i < dispatcher->getNumManifolds(); i++) {
			const btPersistentManifold* m = dispatcher->getManifoldByIndexInternal(i);
			if (m->getNumContacts() == 0) continue;
			const entt::entity a = BodyOwner::Of(m->getBody0()), b = BodyOwner::Of(m->getBody1());
			if (a == b || (!Listens(a) && !Listens(b))) continue;
			for (int c = 0; c < m->getNumContacts(); c++) {
				const btManifoldPoint& p = m->getContactPoint(c);
				if (p.getDistance() > 0.02f) continue;
				const btVector3& w = p.getPositionWorldOnB();
				const btVector3& n = p.m_normalWorldOnB;
				const bool trigger = !m->getBody0()->hasContactResponse() || !m->getBody1()->hasContactResponse();
				// (which of the two is first can change from one frame to the next)
				const bool flip = entt::to_integral(a) > entt::to_integral(b);
				const std::pair<uint32_t, uint32_t> pair = flip ? std::pair{ entt::to_integral(b), entt::to_integral(a) } : std::pair{ entt::to_integral(a), entt::to_integral(b) };
				const glm::vec3 normal = glm::vec3(n.x(), n.y(), n.z()) * (flip ? -1.0f : 1.0f);
				// A solid part of an entity with several bodies (a ragdoll) says more than a trigger
				auto [it, added] = now.try_emplace(pair, Contact{ glm::vec3(w.x(), w.y(), w.z()), normal, trigger });
				if (!added && it->second.Trigger && !trigger) it->second = { glm::vec3(w.x(), w.y(), w.z()), normal, false };
				break;
			}
		}

		auto tell = [&](uint32_t selfID, uint32_t otherID, bool enter, const Contact& c, float sign) {
			const entt::entity self = static_cast<entt::entity>(selfID), other = static_cast<entt::entity>(otherID);
			if (!Listens(self)) return;
			GameEvent event;
			event.What = c.Trigger ? (enter ? GameEvent::Kind::TriggerEnter : GameEvent::Kind::TriggerExit) : (enter ? GameEvent::Kind::CollisionEnter : GameEvent::Kind::CollisionExit);
			if (registry.valid(other)) event.Other = Entity{ other, scene };
			event.Point = c.Point;
			event.Normal = c.Normal * sign;
			GameEvents::Send(*scene, Entity{ self, scene }, event);
		};
		const auto before = std::move(m_Contacts);
		m_Contacts = now;
		for (const auto& [pair, c] : before) if (!now.count(pair)) { tell(pair.first, pair.second, false, c, 1.0f); tell(pair.second, pair.first, false, c, -1.0f); }
		for (const auto& [pair, c] : now) if (!before.count(pair)) { tell(pair.first, pair.second, true, c, 1.0f); tell(pair.second, pair.first, true, c, -1.0f); }
	}

}
