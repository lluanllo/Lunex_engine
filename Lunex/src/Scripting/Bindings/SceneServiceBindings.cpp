#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Physics/PhysicsCore.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/BodyOwner.h"
#include "Asset/Prefab.h"
#include "Scene/SceneLoader.h"
#include "Scripting/Blueprint/BlueprintExec.h"

// "Lunex.Scene": names, ids, hierarchy, world positions, raycasts

namespace Lunex::ScriptBindings {

	void BindSceneService() {
		static SceneService t{};
		t.Size = sizeof(SceneService);
		t.Exists = [](void* e) { return static_cast<bool>(EntityOf(e)); };
		t.GetName = [](void* e, char* out, int size) {
			Entity ent = EntityOf(e);
			return CopyText(ent && ent.HasComponent<TagComponent>() ? ent.GetComponent<TagComponent>().Tag : std::string(), out, size);
		};
		t.SetName = [](void* e, const char* name) {
			Entity ent = EntityFor(e, "scene.SetName");
			if (ent && name && ent.HasComponent<TagComponent>()) ent.GetComponent<TagComponent>().Tag = name;
		};
		t.GetID = [](void* e) -> uint64_t { Entity ent = EntityOf(e); return ent ? static_cast<uint64_t>(ent.GetUUID()) : 0; };
		t.FindByID = [](uint64_t id) -> void* {
			Scene* scene = CurrentScene();
			if (!scene || id == 0) return nullptr;
			Entity ent = scene->GetEntityByUUID(UUID(id));
			return ent ? HandleOf(ent) : nullptr;
		};
		t.GetParent = [](void* e) -> void* {
			Entity ent = EntityOf(e);
			if (!ent) return nullptr;
			Entity parent = CurrentScene()->GetParent(ent);
			return parent ? HandleOf(parent) : nullptr;
		};
		t.SetParent = [](void* e, void* parent) {
			Entity ent = EntityFor(e, "scene.SetParent");
			if (!ent) return;
			Entity p = EntityOf(parent);
			if (parent && !p) Warn("scene.SetParent", e, "was given a parent that was destroyed and is left without one");
			if (p == ent) { Warn("scene.SetParent", e, "cannot be its own parent"); return; }
			if (p) CurrentScene()->SetParent(ent, p);
			else CurrentScene()->RemoveParent(ent);
		};
		t.GetChildCount = [](void* e) {
			Entity ent = EntityOf(e);
			return ent && ent.HasComponent<RelationshipComponent>() ? static_cast<int>(ent.GetComponent<RelationshipComponent>().GetChildCount()) : 0;
		};
		t.GetChild = [](void* e, int index) -> void* {
			Entity ent = EntityOf(e);
			if (!ent || index < 0 || !ent.HasComponent<RelationshipComponent>()) return nullptr;
			const auto& children = ent.GetComponent<RelationshipComponent>().ChildrenIDs;
			if (index >= static_cast<int>(children.size())) return nullptr;
			Entity child = CurrentScene()->GetEntityByUUID(children[index]);
			return child ? HandleOf(child) : nullptr;
		};
		t.Duplicate = [](void* e) -> void* {
			Entity ent = EntityFor(e, "scene.Duplicate");
			if (!ent) return nullptr;
			Entity copy = CurrentScene()->DuplicateEntity(ent);
			return copy ? HandleOf(copy) : nullptr;
		};
		t.GetWorldPosition = [](void* e, float* xyz) {
			Entity ent = EntityOf(e);
			const glm::vec3 p = ent ? glm::vec3(CurrentScene()->GetWorldTransform(ent)[3]) : glm::vec3(0.0f);
			for (int i = 0; i < 3; i++) xyz[i] = p[i];
		};
		t.Raycast = [](const float* from, const float* direction, float distance, void** hitEntity, float* hitPoint, float* hitNormal, float* hitDistance) {
			PhysicsWorld* world = PhysicsCore::Get().GetWorld();
			if (!world || !from || !direction) return false;
			const glm::vec3 o(from[0], from[1], from[2]), d(direction[0], direction[1], direction[2]);
			const float length = glm::length(d);
			if (length < 1e-6f || distance <= 0.0f) return false;
			const auto hit = world->Raycast(o, o + d * (distance / length));
			if (!hit.Hit) return false;
			if (hitEntity) {
				*hitEntity = nullptr;
				if (hit.HitBody && CurrentScene()) {
					Entity ent{ BodyOwner::Of(hit.HitBody), CurrentScene() };
					if (CurrentScene()->IsEntityValid(ent)) *hitEntity = HandleOf(ent);
				}
			}
			for (int i = 0; i < 3; i++) {
				if (hitPoint) hitPoint[i] = hit.HitPoint[i];
				if (hitNormal) hitNormal[i] = hit.HitNormal[i];
			}
			if (hitDistance) *hitDistance = glm::distance(o, hit.HitPoint);
			return true;
		};
		t.SetVisible = [](void* e, bool visible) {
			Entity ent = EntityFor(e, "scene.SetVisible");
			if (!ent) return;
			if (visible) { if (ent.HasComponent<HiddenComponent>()) ent.RemoveComponent<HiddenComponent>(); }
			else if (!ent.HasComponent<HiddenComponent>()) ent.AddComponent<HiddenComponent>();
		};
		t.IsVisible = [](void* e) { const Entity ent = EntityOf(e); return ent && !CurrentScene()->IsHidden(ent); };
		t.Create = [](const char* name, void* parent) -> void* {
			if (!CurrentScene()) return nullptr;
			Entity ent = CurrentScene()->CreateEntity(name ? name : "");
			if (Entity p = EntityOf(parent)) CurrentScene()->SetParent(ent, p);
			else if (parent) Warn("scene.Create", HandleOf(ent), "was given a parent that was destroyed and has none");
			return HandleOf(ent);
		};
		t.Destroy = [](void* e) { if (Entity ent = EntityOf(e)) Blueprint::Detail::PendingDestroy().push_back(static_cast<uint64_t>(ent.GetUUID())); };
		t.Instantiate = [](const char* prefab, const float* position, const float* rotation) -> void* {
			if (!CurrentScene() || !prefab || !position) return nullptr;
			const glm::vec3 turn = rotation ? glm::vec3(rotation[0], rotation[1], rotation[2]) : glm::vec3(0.0f);
			Entity ent = Prefab::Spawn(*CurrentScene(), prefab, { position[0], position[1], position[2] }, turn);
			return ent ? HandleOf(ent) : nullptr;
		};
		t.Preload = [](const char* scenePath) { SceneLoader::Get().Request(scenePath ? scenePath : ""); };
		t.GetPreloadProgress = [] { return SceneLoader::Get().GetProgress(); };
		RegisterService("Lunex.Scene", &t);
	}

}
