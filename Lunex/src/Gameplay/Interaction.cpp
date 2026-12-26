#include "stpch.h"
#include "Interaction.h"

#include "Gameplay/GameEvents.h"
#include "Gameplay/GameplayTags.h"
#include "Input/Gamepad.h"
#include "Input/KeyNames.h"
#include "Interface/UIText.h"
#include "Physics/PhysicsQuery.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/RouteSystem.h"
#include "Scene/Systems/UISystem.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Interaction {

	namespace {
		struct Look { glm::vec3 Eyes, From, Direction; };

		Look LookOf(Scene& scene, Entity who, const InteractorComponent& c) {
			const glm::mat4 world = scene.GetWorldTransform(who);
			Look look;
			look.Eyes = look.From = glm::vec3(world[3]) + glm::mat3(world) * c.Eyes;
			look.Direction = -glm::normalize(glm::vec3(world[2]));
			if (!c.UseCamera) return look;
			for (auto h : scene.GetAllEntitiesWith<TransformComponent, CameraComponent>()) {
				Entity camera{ h, &scene };
				if (!camera.GetComponent<CameraComponent>().Primary) continue;
				const glm::mat4 view = scene.GetWorldTransform(camera);
				look.From = glm::vec3(view[3]);
				look.Direction = -glm::normalize(glm::vec3(view[2]));
				break;
			}
			return look;
		}

		bool Below(Scene& scene, Entity e, Entity ancestor) {
			for (int depth = 0; e && depth < 64; depth++) { if (e == ancestor) return true; e = scene.GetParent(e); }
			return false;
		}

		Entity Best(Scene& scene, Entity who, const InteractorComponent& c) {
			const Look look = LookOf(scene, who, c);
			const float half = glm::radians(std::clamp(c.ViewAngle, 1.0f, 360.0f) * 0.5f);

			// What is exactly where it looks: its size does not matter, only where the ray meets it
			PhysicsQuery::Filter filter;
			filter.Ignore = who;
			filter.Triggers = true;
			Entity aimed;
			glm::vec3 aimedAt(0.0f);
			for (const auto& hit : PhysicsQuery::Cast(scene, {}, look.From, look.Direction, glm::distance(look.From, look.Eyes) + std::max(c.Reach, 0.0f) + 20.0f, filter, true)) {
				Entity e = hit.Target;
				for (int depth = 0; e && !e.HasComponent<InteractableComponent>() && depth < 64; depth++) e = scene.GetParent(e);
				if (e) { aimed = e; aimedAt = hit.Point; break; }
				if (!hit.Trigger) break;   // a wall
			}

			Entity best;
			float bestScore = std::numeric_limits<float>::max();
			const uint64_t whoID = static_cast<uint64_t>(who.GetUUID());
			for (auto h : scene.GetAllEntitiesWith<TransformComponent, InteractableComponent>()) {
				Entity e{ h, &scene };
				if (static_cast<uint64_t>(e.GetUUID()) == whoID || !CanUse(who, e)) continue;
				const auto& target = e.GetComponent<InteractableComponent>();
				const float reach = target.Distance > 0.0f ? target.Distance : c.Reach;
				const glm::mat4 world = scene.GetWorldTransform(e);
				glm::vec3 point = glm::vec3(world * glm::vec4(target.Offset, 1.0f));
				float distance = glm::distance(look.Eyes, point), angle = 0.0f;
				if (e == aimed && glm::distance(look.Eyes, aimedAt) < distance) { distance = glm::distance(look.Eyes, aimedAt); point = aimedAt; }
				if (distance > reach) continue;
				if (e != aimed) {
					glm::vec3 to = point - look.From;
					// (without a camera it does not look up or down: what lies on the floor in front of it counts)
					if (!c.UseCamera) to.y = 0.0f;
					const float length = glm::length(to);
					angle = length > 1e-4f ? std::acos(std::clamp(glm::dot(to / length, look.Direction), -1.0f, 1.0f)) : 0.0f;
					if (angle > half) continue;
				}
				// (the one it had keeps the focus when two are about the same)
				const float score = angle / half + 0.5f * distance / std::max(reach, 0.01f) - static_cast<float>(target.Priority) * 10.0f
					- (c.Focused == static_cast<uint64_t>(e.GetUUID()) ? 0.15f : 0.0f);
				if (score >= bestScore) continue;
				if (c.NeedsSight && distance > 1e-3f) {
					PhysicsQuery::Filter solid;
					solid.Ignore = who;
					const auto hits = PhysicsQuery::Cast(scene, {}, look.Eyes, point - look.Eyes, distance, solid);
					if (!hits.empty() && !(hits[0].Target && (Below(scene, hits[0].Target, e) || Below(scene, e, hits[0].Target)))) continue;
				}
				best = e;
				bestScore = score;
			}
			return best;
		}

		void Tell(Scene& scene, Entity target, GameEvent::Kind what, Entity who) {
			GameEvent event;
			event.What = what;
			event.Other = who;
			GameEvents::Send(scene, target, event);
		}

		void Show(Entity target, const InteractorComponent* c) {
			UIData::Set("interact.available", target ? 1.0 : 0.0);
			UIData::Set("interact.prompt", target ? target.GetComponent<InteractableComponent>().Prompt : std::string());
			UIData::Set("interact.name", target ? target.GetComponent<TagComponent>().Tag : std::string());
			UIData::Set("interact.key", c ? (Gamepad::IsConnected() && !c->Button.empty() ? c->Button : c->Key) : std::string());
			UIData::Set("interact.progress", c ? static_cast<double>(c->Progress) : 0.0);
		}

		bool Pressed(const InteractorComponent& c) {
			if (KeyNames::IsDown(c.Key)) return true;
			const auto& names = Gamepad::ButtonNames();
			const auto it = std::find(names.begin(), names.end(), c.Button);
			return !c.Button.empty() && it != names.end() && Gamepad::IsDown(static_cast<GamepadButton>(it - names.begin()));
		}
	}

	bool CanUse(Entity who, Entity target) {
		if (!target || !target.HasComponent<InteractableComponent>()) return false;
		const auto& t = target.GetComponent<InteractableComponent>();
		return t.Enabled && t.Waiting <= 0.0f && !(t.Once && t.Used) && (t.RequiredTag.empty() || GameplayTags::Has(who, t.RequiredTag));
	}

	bool Use(Scene& scene, Entity who, Entity target) {
		if (!CanUse(who, target)) return false;
		auto& t = target.GetComponent<InteractableComponent>();
		t.Used = true;
		t.Waiting = std::max(t.Cooldown, 0.0f);
		// (copied: whoever hears it may destroy the entity)
		GameEvent message;
		message.Name = t.Event;
		message.Other = who;
		const uint64_t to = t.EventTarget;
		// (before whoever hears it: its script may Resume the route at once)
		RouteSystem::OnInteract(scene, target, who);
		Tell(scene, target, GameEvent::Kind::Interact, who);
		if (message.Name.empty()) return true;
		if (Entity receiver = to ? scene.GetEntityByUUID(UUID(to)) : target; receiver && scene.IsEntityValid(receiver)) GameEvents::Send(scene, receiver, message);
		return true;
	}

	void Update(Scene& scene, float dt) {
		for (auto h : scene.GetAllEntitiesWith<InteractableComponent>()) {
			auto& t = Entity{ h, &scene }.GetComponent<InteractableComponent>();
			t.Waiting = std::max(t.Waiting - dt, 0.0f);
		}

		std::vector<Entity> interactors;
		for (auto h : scene.GetAllEntitiesWith<TransformComponent, InteractorComponent>()) interactors.emplace_back(h, &scene);
		Entity shown;
		const InteractorComponent* shownBy = nullptr;
		for (Entity who : interactors) {
			if (!scene.IsEntityValid(who) || !who.HasComponent<InteractorComponent>()) continue;
			const InteractorComponent asked = who.GetComponent<InteractorComponent>();
			Entity target = asked.Enabled ? Best(scene, who, asked) : Entity{};
			const uint64_t id = target ? static_cast<uint64_t>(target.GetUUID()) : 0;
			if (id != asked.Focused) {
				{ auto& c = who.GetComponent<InteractorComponent>(); c.Focused = id; c.Progress = 0.0f; }
				if (Entity before = asked.Focused ? scene.GetEntityByUUID(UUID(asked.Focused)) : Entity{}) Tell(scene, before, GameEvent::Kind::InteractUnfocus, who);
				if (target) Tell(scene, target, GameEvent::Kind::InteractFocus, who);
				if (!scene.IsEntityValid(who) || !who.HasComponent<InteractorComponent>()) continue;
			}

			auto& c = who.GetComponent<InteractorComponent>();
			const bool down = c.Enabled && !UISystem::IsTyping() && Pressed(c), fresh = down && !c.Down;
			c.Down = down;
			if (!down) { c.Spent = false; c.Progress = 0.0f; }
			bool use = false;
			if (target && down && !c.Spent && scene.IsEntityValid(target) && target.HasComponent<InteractableComponent>()) {
				const float hold = target.GetComponent<InteractableComponent>().HoldTime;
				if (hold <= 0.0f) use = fresh;
				else { c.Progress = std::min(c.Progress + dt / hold, 1.0f); use = c.Progress >= 1.0f; }
			}
			if (use) { c.Spent = true; c.Progress = 0.0f; Use(scene, who, target); }

			if (!shownBy && scene.IsEntityValid(who) && who.HasComponent<InteractorComponent>()) {
				shownBy = &who.GetComponent<InteractorComponent>();
				shown = target && scene.IsEntityValid(target) && CanUse(who, target) ? target : Entity{};
			}
		}
		if (shownBy) Show(shown, shownBy);
	}

	void Reset() { Show({}, nullptr); }

}
