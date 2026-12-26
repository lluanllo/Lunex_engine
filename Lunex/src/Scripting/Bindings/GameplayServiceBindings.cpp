#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include "Gameplay/DebugDraw.h"
#include "Gameplay/GameEvents.h"
#include "Gameplay/GameplayTags.h"
#include "Gameplay/Interaction.h"
#include "Physics/PhysicsQuery.h"
#include "Scene/Systems/FootstepSystem.h"

// "Lunex.Gameplay": physics queries, collision layers, gameplay tags, events, interaction, debug drawing

namespace Lunex::ScriptBindings {

	namespace {
		glm::vec3 V3(const float* v) { return { v[0], v[1], v[2] }; }
		void Put(const glm::vec3& v, float* out) { for (int i = 0; i < 3; i++) out[i] = v[i]; }
		void* HandleOr(Entity e) { return e && CurrentScene() && CurrentScene()->IsEntityValid(e) ? HandleOf(e) : nullptr; }
		const char* Safe(const char* text) { return text ? text : ""; }

		std::vector<std::string> s_HitBones;      // of the last query
		std::vector<std::pair<Entity, int>> s_HitPlaces;      // what was hit, and which triangle

		int Query(const GameplayQuery* q, GameplayHit* out, int max) {
			s_HitBones.clear();
			s_HitPlaces.clear();
			if (!q || !CurrentScene()) return 0;
			PhysicsQuery::Filter filter;
			filter.Layers = PhysicsLayers::MaskOf(Safe(q->Layers));
			filter.Tag = Safe(q->Tag);
			filter.Ignore = EntityOf(q->Ignore);
			filter.Triggers = q->Triggers != 0;
			filter.Draw = q->Draw;
			PhysicsQuery::Shape shape;
			shape.Type = static_cast<PhysicsQuery::Shape::Kind>(std::clamp(q->Shape, 0, 3));
			shape.Size = V3(q->Size);
			shape.Rotation = glm::quat(glm::radians(V3(q->Rotation)));
			const auto hits = q->Mode == 2 ? PhysicsQuery::Overlap(*CurrentScene(), shape, V3(q->From), filter)
				: PhysicsQuery::Cast(*CurrentScene(), shape, V3(q->From), V3(q->Direction), q->Distance, filter, q->Mode == 1);
			for (int i = 0; out && i < max && i < static_cast<int>(hits.size()); i++) {
				const auto& h = hits[static_cast<size_t>(i)];
				out[i].Entity = HandleOr(h.Target);
				Put(h.Point, out[i].Point);
				Put(h.Normal, out[i].Normal);
				out[i].Distance = h.Distance;
				out[i].Trigger = h.Trigger ? 1 : 0;
				s_HitBones.push_back(h.Bone);
				s_HitPlaces.emplace_back(h.Target, h.Triangle);
			}
			return static_cast<int>(hits.size());
		}

		GameEvent MessageOf(const char* name, float value, const char* text, void* sender) {
			GameEvent e;
			e.Name = Safe(name);
			e.Value = glm::vec4(value);
			e.Text = Safe(text);
			e.Other = EntityOf(sender);
			return e;
		}

		// The texts stay valid until the next call
		bool NextEvent(void* entity, uint64_t* cursor, GameplayEvent* out) {
			Entity e = EntityOf(entity);
			const GameEvent* event = e && cursor && out ? GameEvents::Next(e, *cursor) : nullptr;
			if (!event) return false;
			static std::string s_Name, s_Text;
			s_Name = event->Name;
			s_Text = event->Text;
			out->Kind = static_cast<int>(event->What);
			out->Name = s_Name.c_str();
			out->Text = s_Text.c_str();
			for (int i = 0; i < 4; i++) out->Value[i] = event->Value[i];
			out->Other = HandleOr(event->Other);
			Put(event->Point, out->Point);
			Put(event->Normal, out->Normal);
			return true;
		}

		InteractableComponent* InteractableFor(void* entity, const char* function) {
			return ComponentFor<InteractableComponent>(entity, function, "has no Interactable component");
		}

		void Draw(int shape, const float* a, const float* b, const float* rotation, const float* color, float seconds) {
			if (!a || !b || !color) return;
			const glm::quat turn = rotation ? glm::quat(glm::radians(V3(rotation))) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
			switch (shape) {
				case 0: DebugDraw::Line(V3(a), V3(b), V3(color), seconds); break;
				case 1: DebugDraw::Arrow(V3(a), V3(b), V3(color), seconds); break;
				case 2: DebugDraw::Sphere(V3(a), b[0], V3(color), seconds); break;
				case 3: DebugDraw::Box(V3(a), V3(b), turn, V3(color), seconds); break;
				case 4: DebugDraw::Capsule(V3(a), b[0], b[1], turn, V3(color), seconds); break;
				case 5: DebugDraw::Point(V3(a), V3(color), seconds, b[0]); break;
			}
		}
	}

	void BindGameplayService() {
		static GameplayService t{};
		t.Size = sizeof(GameplayService);
		t.Query = Query;
		t.GetLayer = [](void* e, char* out, int size) { Entity entity = EntityOf(e); return CopyText(entity ? PhysicsLayers::Name(PhysicsLayers::Of(entity)) : std::string(), out, size); };
		t.SetLayer = [](void* e, const char* layer) {
			if (PhysicsLayers::Set(EntityOf(e), PhysicsLayers::Find(Safe(layer)))) return true;
			if (EntityFor(e, "physics.SetLayer")) {
				if (PhysicsLayers::Find(Safe(layer)) < 0) Warn("physics.SetLayer", e, "cannot go to a collision layer that does not exist:", Safe(layer));
				else Warn("physics.SetLayer", e, "has no Rigidbody 3D or Character Controller to give a layer to");
			}
			return false;
		};

		t.HasTag = [](void* e, const char* tag) { return GameplayTags::Has(EntityOf(e), Safe(tag)); };
		t.AddTag = [](void* e, const char* tag) {
			if (GameplayTags::Add(EntityOf(e), Safe(tag))) return true;
			EntityFor(e, "tags.Add");   // (false too when it had the tag already)
			return false;
		};
		t.RemoveTag = [](void* e, const char* tag) { return GameplayTags::Remove(EntityOf(e), Safe(tag)); };
		t.FindTagged = [](const char* tag, void** out, int max) {
			if (!CurrentScene()) return 0;
			const auto found = GameplayTags::Find(*CurrentScene(), Safe(tag));
			for (int i = 0; out && i < max && i < static_cast<int>(found.size()); i++) out[i] = HandleOf(found[static_cast<size_t>(i)]);
			return static_cast<int>(found.size());
		};
		t.NearestTagged = [](const char* tag, const float* to, float radius, void* except) -> void* {
			return CurrentScene() && to ? HandleOr(GameplayTags::Nearest(*CurrentScene(), Safe(tag), V3(to), radius, EntityOf(except))) : nullptr;
		};

		t.NextEvent = NextEvent;
		t.SendEvent = [](void* target, const char* name, float value, const char* text, void* sender) {
			if (Entity e = EntityFor(target, "SendEvent")) GameEvents::Send(*CurrentScene(), e, MessageOf(name, value, text, sender));
		};
		t.Broadcast = [](const char* name, float value, const char* text, void* sender) { if (CurrentScene()) GameEvents::Broadcast(*CurrentScene(), MessageOf(name, value, text, sender)); };

		t.GetFocused = [](void* who) -> void* {
			Entity e = EntityOf(who);
			if (!e || !e.HasComponent<InteractorComponent>()) return nullptr;
			const uint64_t id = e.GetComponent<InteractorComponent>().Focused;
			return id ? HandleOr(CurrentScene()->GetEntityByUUID(UUID(id))) : nullptr;
		};
		t.Interact = [](void* who, void* target) {
			if (CurrentScene() && Interaction::Use(*CurrentScene(), EntityOf(who), EntityOf(target))) return true;
			InteractableFor(target, "interaction.Use");
			return false;
		};
		t.SetInteractable = [](void* e, bool enabled) { if (auto* c = InteractableFor(e, "interaction.SetEnabled")) c->Enabled = enabled; };
		t.SetPrompt = [](void* e, const char* prompt) { if (auto* c = InteractableFor(e, "interaction.SetPrompt"); c && prompt) c->Prompt = prompt; };

		t.Draw = Draw;
		t.Label = [](const float* at, const char* text, const float* color, float seconds) { if (at && text && color) DebugDraw::Text(V3(at), text, V3(color), seconds); };
		t.GetHitBone = [](int hit, char* out, int size) {
			return CopyText(hit >= 0 && hit < static_cast<int>(s_HitBones.size()) ? s_HitBones[static_cast<size_t>(hit)] : std::string(), out, size);
		};
		t.GetHitSurface = [](int hit, char* out, int size) {
			if (hit < 0 || hit >= static_cast<int>(s_HitPlaces.size())) return CopyText(std::string(), out, size);
			const auto& [entity, triangle] = s_HitPlaces[static_cast<size_t>(hit)];
			return CopyText(FootstepSystem::SurfaceAt(entity, triangle), out, size);
		};
		RegisterService("Lunex.Gameplay", &t);
	}

}
