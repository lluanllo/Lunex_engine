#include "stpch.h"
#include "GasSystem.h"

#include "Physics/Physics.h"
#include "Physics/PhysicsExplosion.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Simulation/SimAsset.h"
#include "Simulation/SimGraph.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace Lunex {

	namespace {
		void ForEachBelow(Scene& scene, Entity entity, const std::function<void(Entity)>& fn) {
			fn(entity);
			for (Entity child : scene.GetChildren(entity)) ForEachBelow(scene, child, fn);
		}
	}

	// What the liquid did to the bodies in it, for as long as this frame lasts. It was measured a few frames ago: a body is
	// never pushed up faster than it would float, nor does it go on by itself
	static void FloatBodies(const entt::registry& registry, Scene& scene, const GasDomainComponent& domain, float dt) {
		for (const LiquidPush& push : domain.State.Pushes) {
			const auto e = static_cast<entt::entity>(push.Entity);
			Entity entity{ e, &scene };
			if (!registry.valid(e) || !entity.HasComponent<Rigidbody3DComponent>()) continue;
			auto* body = static_cast<RigidBodyComponent*>(entity.GetComponent<Rigidbody3DComponent>().RuntimeBody);
			if (!body || body->GetMass() <= 0.0f) continue;
			const float mass = body->GetMass(), most = 40.0f * mass, strength = glm::length(push.Force);
			const glm::vec3 force = strength > most ? push.Force * (most / strength) : push.Force;
			const float keep = std::exp(-1.8f * push.Wet * dt);
			body->Activate();
			body->ApplyCentralImpulse(force * dt);
			body->ApplyTorqueImpulse((strength > most ? push.Torque * (most / strength) : push.Torque) * dt);
			body->SetLinearVelocity(push.Flow + (body->GetLinearVelocity() - push.Flow) * keep);
			body->SetAngularVelocity(body->GetAngularVelocity() * keep * keep);
		}
	}

	bool GasSystem::HasFire(Scene& scene, Entity entity) {
		bool has = false;
		ForEachBelow(scene, entity, [&](Entity e) { has = has || e.HasComponent<GasDomainComponent>() || e.HasComponent<GasSourceComponent>(); });
		return has;
	}

	void GasSystem::Start(Scene& scene, Entity entity) {
		ForEachBelow(scene, entity, [](Entity e) {
			if (e.HasComponent<GasDomainComponent>() && !e.GetComponent<GasDomainComponent>().Asset.empty()) {
				auto& domain = e.GetComponent<GasDomainComponent>();
				domain.Feeds = true;
				domain.State.Time = 0.0;   // (what is still there goes on: it is another one on top)
			}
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
			if (e.HasComponent<GasDomainComponent>()) e.GetComponent<GasDomainComponent>().Feeds = false;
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
		ForEachBelow(scene, entity, [&](Entity e) {
			feeding = feeding || (e.HasComponent<GasSourceComponent>() && e.GetComponent<GasSourceComponent>().IsFeeding());
			if (!e.HasComponent<GasDomainComponent>()) return;
			const auto& domain = e.GetComponent<GasDomainComponent>();
			if (domain.Feeds && domain.State.Graph) for (const Sim::Emitter& emitter : domain.State.Graph->Emitters) feeding = feeding || emitter.Feeds;
		});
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

	void GasSystem::Evaluate(Entity entity, GasDomainComponent& domain, double before, bool runtime) {
		CachedAsset& cached = m_Assets[domain.Asset];
		if (cached.Age >= 1.0f) {
			cached.Asset = Sim::SimAsset::GetOrLoad(Project::ResolveAssetPath(domain.Asset));
			cached.Age = 0.0f;
		}
		if (!cached.Asset || !cached.Asset->Graph) {
			domain.State.Graph.reset();
			domain.State.Errors = { { 0, "Simulation not found: " + domain.Asset } };
			return;
		}
		if (const Sim::Frame* last = domain.State.Graph.get(); last && last->Loop && last->Duration > 0.0f && domain.State.Time >= last->Duration) { domain.Restart(); before = 0.0; }
		Sim::Result result = Sim::Evaluate(*cached.Asset->Graph, { static_cast<float>(domain.State.Time), domain.Values });
		domain.State.Graph = result.What;
		domain.State.Errors = std::move(result.Errors);
		if (!domain.State.Graph || !domain.Feeds || !entity.GetScene()) return;
		for (const Sim::Push& push : domain.State.Graph->Pushes) {
			if (!Sim::StartsBetween(static_cast<float>(before), static_cast<float>(domain.State.Time), push.Start, push.Every)) continue;
			const glm::mat4 world = entity.GetScene()->GetWorldTransform(entity);
			const float scale = glm::length(glm::vec3(world[1]));
			domain.State.Blasts++;
			domain.State.BlastAt = glm::vec3(world * glm::vec4(push.Middle, 1.0f));
			domain.State.BlastSize = push.Radius * scale * 0.2f;
			if (runtime) PhysicsExplosion::Push(*entity.GetScene(), domain.State.BlastAt, push.Radius * scale, push.Force, 0.25f);
		}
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
			const float pace = domain.State.Graph ? domain.State.Graph->Gas.TimeScale : 1.0f;
			const double before = domain.State.Time;
			domain.State.Time += static_cast<double>(dt * std::clamp(domain.TimeScale * pace, 0.0f, 4.0f));
			if (!domain.Asset.empty()) Evaluate({ e, m_Context->OwningScene }, domain, before, runtime);
			else domain.State.Graph.reset();
			if (runtime && !domain.State.Pushes.empty() && m_Context->OwningScene) FloatBodies(*m_Context->Registry, *m_Context->OwningScene, domain, dt);
			domain.State.Pushes.clear();   // (once: the next image brings what there is then)
			any = true;
		}
		for (auto& [path, cached] : m_Assets) cached.Age += static_cast<float>(ts);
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
			if (runtime && source.Force > 0.0f && source.StartedSince(before)) blasts.push_back(e);
		}
		for (entt::entity e : blasts) {
			const auto& source = m_Context->Registry->get<GasSourceComponent>(e);
			if (scene) PhysicsExplosion::Push(*scene, glm::vec3(scene->GetWorldTransform({ e, scene })[3]), source.ForceRadius, source.Force, 0.25f);
		}
	}

}
