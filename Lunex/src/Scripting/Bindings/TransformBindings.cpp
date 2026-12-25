#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

// Position, rotation and scale (TransformComponent)

namespace Lunex::ScriptBindings {

	void BindTransform(EngineContext& context) {
		// === TRANSFORM COMPONENT ===
		context.GetEntityPosition = [](void* entity, Vec3* outPosition) {
			Entity ent = EntityOf(entity);
			if (!ent || !outPosition) return;
			if (ent.HasComponent<TransformComponent>()) {
				auto& transform = ent.GetComponent<TransformComponent>();
				outPosition->x = transform.Translation.x;
				outPosition->y = transform.Translation.y;
				outPosition->z = transform.Translation.z;
			}
		};

		context.SetEntityPosition = [](void* entity, const Vec3* position) {
			Entity ent = EntityFor(entity, "transform.SetPosition");
			if (!ent || !position) return;
			if (ent.HasComponent<TransformComponent>()) {
				auto& transform = ent.GetComponent<TransformComponent>();
				transform.Translation.x = position->x;
				transform.Translation.y = position->y;
				transform.Translation.z = position->z;
			}
		};

		context.GetEntityRotation = [](void* entity, Vec3* outRotation) {
			Entity ent = EntityOf(entity);
			if (!ent || !outRotation) return;
			if (ent.HasComponent<TransformComponent>()) {
				auto& transform = ent.GetComponent<TransformComponent>();
				outRotation->x = transform.Rotation.x;
				outRotation->y = transform.Rotation.y;
				outRotation->z = transform.Rotation.z;
			}
		};

		context.SetEntityRotation = [](void* entity, const Vec3* rotation) {
			Entity ent = EntityFor(entity, "transform.SetRotation");
			if (!ent || !rotation) return;
			if (ent.HasComponent<TransformComponent>()) {
				auto& transform = ent.GetComponent<TransformComponent>();
				transform.Rotation.x = rotation->x;
				transform.Rotation.y = rotation->y;
				transform.Rotation.z = rotation->z;
			}
		};

		context.GetEntityScale = [](void* entity, Vec3* outScale) {
			Entity ent = EntityOf(entity);
			if (!ent || !outScale) return;
			if (ent.HasComponent<TransformComponent>()) {
				auto& transform = ent.GetComponent<TransformComponent>();
				outScale->x = transform.Scale.x;
				outScale->y = transform.Scale.y;
				outScale->z = transform.Scale.z;
			}
		};

		context.SetEntityScale = [](void* entity, const Vec3* scale) {
			Entity ent = EntityFor(entity, "transform.SetScale");
			if (!ent || !scale) return;
			if (ent.HasComponent<TransformComponent>()) {
				auto& transform = ent.GetComponent<TransformComponent>();
				transform.Scale.x = scale->x;
				transform.Scale.y = scale->y;
				transform.Scale.z = scale->z;
			}
		};

	}

}
