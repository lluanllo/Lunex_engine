#include "stpch.h"
#include "GasSystem.h"

#include "Physics/PhysicsExplosion.h"
#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace Lunex {

	namespace {
		// It began to feed between `before` and its age now
		bool Starts(const GasSourceComponent& source, double before) {
			const double first = source.Delay;
			if (source.Age < first) return false;
			if (before < first || before == 0.0) return true;
			const double every = source.Duration > 0.0f ? source.Repeat : 0.0f;
			return every > 0.0 && std::floor((source.Age - first) / every) > std::floor((before - first) / every);
		}
	}

	namespace {
		void ForEachBelow(Scene& scene, Entity entity, const std::function<void(Entity)>& fn) {
			fn(entity);
			for (Entity child : scene.GetChildren(entity)) ForEachBelow(scene, child, fn);
		}
	}

	bool GasSystem::HasFire(Scene& scene, Entity entity) {
		bool has = false;
		ForEachBelow(scene, entity, [&](Entity e) { has = has || e.HasComponent<GasDomainComponent>() || e.HasComponent<GasSourceComponent>(); });
		return has;
	}

	void GasSystem::Start(Scene& scene, Entity entity) {
		ForEachBelow(scene, entity, [](Entity e) {
			if (e.HasComponent<GasSourceComponent>()) {
				auto& source = e.GetComponent<GasSourceComponent>();
				source.Enabled = true;
				source.Age = 0.0;
			}
			if (e.HasComponent<ParticleSystemComponent>()) e.GetComponent<ParticleSystemComponent>().Play();
			if (e.HasComponent<GeometryNodesComponent>()) e.GetComponent<GeometryNodesComponent>().State.Particles.Play();
		});
	}

	void GasSystem::Stop(Scene& scene, Entity entity) {
		ForEachBelow(scene, entity, [](Entity e) {
			if (e.HasComponent<GasSourceComponent>()) e.GetComponent<GasSourceComponent>().Enabled = false;
			if (e.HasComponent<ParticleSystemComponent>()) e.GetComponent<ParticleSystemComponent>().Stop();
			if (e.HasComponent<GeometryNodesComponent>()) e.GetComponent<GeometryNodesComponent>().State.Particles.Stop();
		});
	}

	void GasSystem::Clear(Scene& scene, Entity entity) {
		if (Entity domain = DomainOf(scene, entity)) domain.GetComponent<GasDomainComponent>().Restart();
	}

	bool GasSystem::IsFeeding(Scene& scene, Entity entity) {
		bool feeding = false;
		ForEachBelow(scene, entity, [&](Entity e) { feeding = feeding || (e.HasComponent<GasSourceComponent>() && e.GetComponent<GasSourceComponent>().IsFeeding()); });
		return feeding;
	}

	Entity GasSystem::DomainOf(Scene& scene, Entity entity) {
		for (Entity e = entity; e; e = scene.GetParent(e))
			if (e.HasComponent<GasDomainComponent>()) return e;
		Entity found;
		ForEachBelow(scene, entity, [&](Entity e) { if (!found && e.HasComponent<GasDomainComponent>()) found = e; });
		return found;
	}

	void GasSystem::OnRuntimeStart(SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		for (auto [e, domain] : m_Context->Registry->view<GasDomainComponent>().each()) domain.Restart();
		for (auto [e, source] : m_Context->Registry->view<GasSourceComponent>().each()) source.Age = 0.0;
	}

	void GasSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		// (a long frame is a slower moment, not a hole in time: a blast lasts a few steps)
		const float dt = std::min(static_cast<float>(ts), 1.0f / 25.0f);
		const bool runtime = mode == SceneMode::Play || mode == SceneMode::Simulate;
		static uint64_t s_NextId = 0;
		bool any = false;
		for (auto [e, domain] : m_Context->Registry->view<GasDomainComponent>().each()) {
			if (domain.State.Id == 0) domain.State.Id = ++s_NextId;
			if (!runtime && !domain.PreviewInEditor) continue;
			domain.State.Time += static_cast<double>(dt * std::clamp(domain.TimeScale, 0.0f, 4.0f));
			any = true;
		}
		if (!any) return;
		Scene* scene = m_Context->OwningScene;
		std::vector<entt::entity> blasts;
		for (auto [e, source] : m_Context->Registry->view<GasSourceComponent>().each()) {
			if (!source.Enabled) continue;
			// (at the pace of the domain it hangs from: slowed down, a blast has to last the same steps)
			Entity parent = scene ? scene->GetParent(Entity{ e, scene }) : Entity{};
			const float pace = parent && parent.HasComponent<GasDomainComponent>() ? std::clamp(parent.GetComponent<GasDomainComponent>().TimeScale, 0.0f, 4.0f) : 1.0f;
			const double before = source.Age;
			source.Age += static_cast<double>(dt * pace);
			if (runtime && source.Force > 0.0f && Starts(source, before)) blasts.push_back(e);
		}
		for (entt::entity e : blasts) {
			const auto& source = m_Context->Registry->get<GasSourceComponent>(e);
			if (scene) PhysicsExplosion::Push(*scene, glm::vec3(scene->GetWorldTransform({ e, scene })[3]), source.ForceRadius, source.Force, 0.25f);
		}
	}

}
