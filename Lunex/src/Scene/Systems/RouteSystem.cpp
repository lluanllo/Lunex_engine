#include "stpch.h"
#include "RouteSystem.h"

#include "AI/BehaviorActions.h"
#include "AI/BehaviorRun.h"
#include "AI/Steering.h"
#include "Gameplay/GameEvents.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/BehaviorSystem.h"
#include "Scene/Systems/NavigationSystem.h"

#include <algorithm>

namespace Lunex {

	namespace {
		// In the space of the world: the handles are directions
		std::vector<Math::SplinePoint> InWorld(const std::vector<Math::SplinePoint>& points, const glm::mat4& world) {
			std::vector<Math::SplinePoint> out = points;
			for (auto& p : out) {
				p.Position = glm::vec3(world * glm::vec4(p.Position, 1.0f));
				p.TangentIn = glm::mat3(world) * p.TangentIn;
				p.TangentOut = glm::mat3(world) * p.TangentOut;
			}
			return out;
		}
	}

	Math::Spline RouteSystem::CurveOf(Scene& scene, Entity curve) {
		if (!curve || !curve.HasComponent<CurveComponent>()) return {};
		const auto& c = curve.GetComponent<CurveComponent>();
		return Math::Spline(InWorld(c.Points, scene.GetWorldTransform(curve)), c.Kind, c.Closed);
	}

	Entity RouteSystem::CurveEntity(Scene& scene, Entity entity) {
		if (!entity || !entity.HasComponent<RouteComponent>()) return {};
		const uint64_t id = entity.GetComponent<RouteComponent>().Curve;
		Entity curve = id ? scene.GetEntityByUUID(UUID(id)) : entity;
		return curve && scene.IsEntityValid(curve) && curve.HasComponent<CurveComponent>() ? curve : Entity{};
	}

	bool RouteSystem::StartOf(Scene& scene, Entity entity, glm::mat4& world) {
		const Math::Spline curve = CurveOf(scene, CurveEntity(scene, entity));
		if (curve.Empty()) return false;
		const auto& c = entity.GetComponent<RouteComponent>();
		const float at = std::clamp(c.Start, 0.0f, 1.0f) * curve.Length();
		const glm::mat4 now = scene.GetWorldTransform(entity);
		const bool held = c.Mode == Route::Mode::Held;
		glm::vec3 position = curve.PositionAt(at), way = curve.TangentAt(at);
		if (!held && (entity.HasComponent<CharacterController3DComponent>() || entity.HasComponent<Rigidbody3DComponent>() || entity.HasComponent<NavAgentComponent>())) position.y = now[3].y;
		if (!held) way.y = 0.0f;
		world = now;
		if (c.FaceMovement && glm::length(way) > 1e-4f) {
			const glm::vec3 scale(glm::length(glm::vec3(now[0])), glm::length(glm::vec3(now[1])), glm::length(glm::vec3(now[2])));
			const glm::vec3 back = -glm::normalize(way), up(0.0f, 1.0f, 0.0f);
			glm::vec3 right = glm::cross(up, back);   // (straight up, it keeps the side it had)
			right = glm::normalize(glm::length(right) > 1e-3f ? right : glm::cross(glm::vec3(now[1]), back) + glm::vec3(1e-5f, 0.0f, 0.0f));
			world[0] = glm::vec4(right * scale.x, 0.0f);
			world[1] = glm::vec4(glm::cross(back, right) * scale.y, 0.0f);
			world[2] = glm::vec4(back * scale.z, 0.0f);
		}
		world[3] = glm::vec4(position, 1.0f);
		return true;
	}

	void RouteSystem::OnInteract(Scene& scene, Entity target, Entity who) {
		// The route may be on a parent of what is used
		for (int depth = 0; target && scene.IsEntityValid(target) && depth < 64; depth++, target = scene.GetParent(target)) {
			if (!target.HasComponent<RouteComponent>()) continue;
			auto& c = target.GetComponent<RouteComponent>();
			if (c.Enabled && c.PauseOnInteract) Route::Attend(c.Run, c.InteractTime, who ? static_cast<uint64_t>(who.GetUUID()) : 0);
			return;
		}
	}

	const Math::Spline* RouteSystem::Curve(Entity curve) {
		const auto& c = curve.GetComponent<CurveComponent>();
		const glm::mat4 world = m_Context->OwningScene->GetWorldTransform(curve);
		Cached& cached = m_Curves[static_cast<uint32_t>(curve)];
		if (cached.Kind != static_cast<int>(c.Kind) || cached.Closed != c.Closed || cached.World != world || cached.Points != c.Points) {
			cached.Points = c.Points;
			cached.World = world;
			cached.Kind = static_cast<int>(c.Kind);
			cached.Closed = c.Closed;
			cached.Curve.Build(InWorld(c.Points, world), c.Kind, c.Closed);
		}
		return &cached.Curve;
	}

	// Once, when the route stops driving it: whoever takes it afterwards is not stopped every frame
	void RouteSystem::Halt(Entity entity) {
		if (!m_Goals.erase(static_cast<uint32_t>(entity))) return;
		if (entity.HasComponent<NavAgentComponent>())
			if (NavigationSystem* nav = NavigationSystem::Of(*m_Context->OwningScene)) { nav->SetSpeedOverride(entity, 0.0f); nav->StopAgent(entity); }
		AI::Steering::Halt(entity);
	}

	void RouteSystem::OnRuntimePrepare(SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		for (const auto e : m_Context->Registry->view<RouteComponent>())
			if (auto& c = m_Context->Registry->get<RouteComponent>(e); c.Saved) { c.Run = *c.Saved; c.Saved.reset(); }
	}

	void RouteSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		for (const auto e : registry.view<RouteComponent>())
			if (const auto& c = registry.get<RouteComponent>(e); c.Mode == Route::Mode::Held && c.Enabled) Hold(Entity{ e, m_Context->OwningScene });
		const float dt = static_cast<float>(ts);
		if (mode != SceneMode::Play || dt <= 0.0f) return;
		// Collected first: what a stop sends may create and destroy entities
		std::vector<entt::entity> all;
		for (const auto e : registry.view<RouteComponent>()) all.push_back(e);
		for (const auto e : all)
			if (registry.valid(e) && registry.all_of<RouteComponent>(e) && registry.get<RouteComponent>(e).Mode != Route::Mode::Held) Update(Entity{ e, m_Context->OwningScene }, dt);
	}

	void RouteSystem::Hold(Entity entity) {
		Scene& scene = *m_Context->OwningScene;
		glm::mat4 to;
		if (!StartOf(scene, entity, to)) return;
		const glm::mat4 now = scene.GetWorldTransform(entity);
		float off = 0.0f;
		for (int i = 0; i < 4; i++) off = std::max(off, glm::length(to[i] - now[i]));
		if (off > 1e-4f) scene.SetWorldTransform(entity, to);
	}

	void RouteSystem::Update(Entity entity, float dt) {
		Scene& scene = *m_Context->OwningScene;
		auto& c = entity.GetComponent<RouteComponent>();
		const Entity curveEntity = CurveEntity(scene, entity);
		if (!c.Enabled || !curveEntity) { Halt(entity); return; }
		const Math::Spline& curve = *Curve(curveEntity);
		if (curve.Empty()) { Halt(entity); return; }
		Route::State& run = c.Run;
		const float length = curve.Length();
		if (!run.Started) {
			run.Started = true;
			run.Distance = std::clamp(c.Start, 0.0f, 1.0f) * length;
			c.LastPosition = AI::Steering::PositionOf(scene, entity);
		}

		// A behavior tree that is moving it wins; afterwards it goes back to the closest point
		if (AI::BehaviorRun* tree = BehaviorSystem::Of(entity); tree && tree->SharedState()->Moving) {
			if (auto it = m_Goals.find(static_cast<uint32_t>(entity)); it != m_Goals.end()) {
				if (NavigationSystem* nav = NavigationSystem::Of(scene)) nav->SetSpeedOverride(entity, 0.0f);
				m_Goals.erase(it);
			}
			if (run.Now == Route::Status::Walking || run.Now == Route::Status::Waiting) { Route::Pause(run); Route::Resume(run); }
			return;
		}

		const glm::vec3 at = AI::Steering::PositionOf(scene, entity);
		if (run.Rejoin) Route::Return(run, curve.Closest(at));

		NavigationSystem* nav = entity.HasComponent<NavAgentComponent>() && entity.GetComponent<NavAgentComponent>().Enabled ? NavigationSystem::Of(scene) : nullptr;
		if (nav && !nav->GetNavMesh()) nav = nullptr;
		const bool walks = nav || AI::Steering::Walks(entity);
		auto gapTo = [&](float distance) {
			glm::vec3 d = curve.PositionAt(distance) - at;
			if (walks) d.y = 0.0f;
			return glm::length(d);
		};

		const float speed = Route::SpeedOf(run, c.Speed);
		// Blocked: it should be moving and stays where it was
		const bool wantsToMove = Route::IsWalking(run);
		if (!wantsToMove || glm::length(at - c.LastPosition) > 0.1f) { c.LastPosition = at; c.Still = 0.0f; }
		else c.Still += dt;

		Route::Input in;
		in.Length = length;
		in.Speed = c.Speed;
		in.How = c.Mode;
		in.Dt = dt;
		in.Gap = gapTo(run.Distance);
		// How far ahead the wanted point goes: enough for a Nav Agent not to slow down
		in.Lead = nav ? 1.4f : walks ? std::max(0.6f, speed * 0.25f) : 0.01f;
		in.Arrive = walks ? 0.35f : 0.01f;
		in.Stalled = c.Still > 2.0f;
		const Route::Status before = run.Now;
		const int reached = Route::Advance(run, in, c.Stops);

		if (before == Route::Status::Waiting && run.Now == Route::Status::Walking && c.ClipBefore >= 0) {
			if (entity.HasComponent<AnimatorComponent>()) entity.GetComponent<AnimatorComponent>().Play(c.ClipBefore);
			c.ClipBefore = -1;
		}

		if (run.Now == Route::Status::Attending) {
			Halt(entity);
			Entity who = run.Interactor ? scene.GetEntityByUUID(UUID(run.Interactor)) : Entity{};
			if (c.FaceInteractor && who && scene.IsEntityValid(who)) AI::Steering::TurnTo(scene, entity, AI::Steering::PositionOf(scene, who), 360.0f, dt);
		}
		else if (run.Now == Route::Status::Waiting || run.Now == Route::Status::Paused || run.Now == Route::Status::Finished) {
			Halt(entity);
		}
		else {
			const glm::vec3 goal = curve.PositionAt(run.Distance);
			const float pace = Route::SpeedOf(run, c.Speed);
			if (nav) {
				nav->SetSpeedOverride(entity, pace);
				NavigationSystem::AgentInfo info;
				nav->GetAgent(entity, info);
				const auto last = m_Goals.find(static_cast<uint32_t>(entity));
				const bool moved = last == m_Goals.end() || glm::length(goal - last->second) > 0.3f;
				// (asked again when the point moved, or it stopped short of it)
				if ((moved || (info.State != NavigationSystem::AgentState::Moving && info.State != NavigationSystem::AgentState::OffMesh && gapTo(run.Distance) > in.Arrive))
					&& nav->MoveAgent(entity, goal))
					m_Goals[static_cast<uint32_t>(entity)] = goal;
			}
			else {
				m_Goals[static_cast<uint32_t>(entity)] = goal;
				if (gapTo(run.Distance) > 1e-3f) {
					if (c.FaceMovement) AI::Steering::TurnTo(scene, entity, goal, 540.0f, dt);
					// (a transform is put exactly there: going back from attending it may have far to go)
					if (pace > 0.0f) AI::Steering::Move(scene, entity, goal, pace, false, dt);
				}
				else AI::Steering::Halt(entity);
			}
		}

		// Last: a script may answer the event at once
		if (reached < 0) return;
		const Route::Stop stop = c.Stops[static_cast<size_t>(reached)];
		if (run.Now == Route::Status::Waiting) Halt(entity);
		if (!stop.Animation.empty() && entity.HasComponent<AnimatorComponent>()) {
			const auto& animator = entity.GetComponent<AnimatorComponent>();
			const int previous = animator.Graph.empty() ? animator.ClipIndex : -1;
			float duration = 0.0f;
			if (AI::Actions::PlayClip(entity, stop.Animation, {}, 1.0f, duration) && previous >= 0 && stop.Wait > 0.0f) c.ClipBefore = previous;
		}
		if (!stop.Event.empty()) {
			GameEvent event;
			event.Name = stop.Event;
			event.Other = entity;
			GameEvents::Send(scene, entity, event);
		}
	}

}
