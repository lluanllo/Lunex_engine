#include "stpch.h"
#include "PhysicsExplosion.h"

#include "Physics/Physics.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Scene/Systems/RagdollSystem.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scene/Systems/CableSystem.h"
#include "Scene/Systems/WaterSystem.h"
#include "Scene/Systems/LooseGroundSystem.h"
#include "Scene/Systems/TerrainSystem.h"

#include <algorithm>

namespace Lunex::PhysicsExplosion {

	int Push(Scene& scene, const glm::vec3& center, float radius, float force, float upwards) {
		radius = std::max(radius, 0.01f);
		int count = 0;
		// What breaks first: its pieces are pushed too, and it may have lost its body
		if (auto* destruction = scene.GetSystem<DestructionSystem>()) count += destruction->Blast(center, radius, force, upwards);
		if (auto* soft = scene.GetSystem<SoftBodySystem>()) count += soft->Blast(center, radius, force, upwards);
		if (auto* water = scene.GetSystem<WaterSystem>()) water->Blast(center, radius, force);
		if (auto* loose = scene.GetSystem<LooseGroundSystem>()) loose->Blast(center, radius, force);
		TerrainSystem::Blast(scene, center, radius);
		// The impulse on something at `position`; false: too far
		const auto impulseAt = [&](const glm::vec3& position, glm::vec3& impulse) {
			glm::vec3 d = position - center;
			const float l = glm::length(d);
			if (l > radius) return false;
			d = l > 1e-4f ? d / l : glm::vec3(0.0f, 1.0f, 0.0f);
			d.y += upwards;
			impulse = d * force * (1.0f - l / radius);
			return true;
		};
		// (a rope weighs little: it goes with the air, whatever the force is)
		for (auto e : scene.GetAllEntitiesWith<CableComponent>()) CableSystem::Blast(Entity{ e, &scene }.GetComponent<CableComponent>(), center, radius, std::min(force * 0.05f, 25.0f));
		glm::vec3 impulse;
		for (auto e : scene.GetAllEntitiesWith<Rigidbody3DComponent, TransformComponent>()) {
			auto* body = static_cast<RigidBodyComponent*>(Entity{ e, &scene }.GetComponent<Rigidbody3DComponent>().RuntimeBody);
			if (!body || !impulseAt(body->GetPosition(), impulse)) continue;
			body->Activate();
			body->ApplyCentralImpulse(impulse);
			count++;
		}
		for (auto e : scene.GetAllEntitiesWith<RagdollComponent>()) {
			auto& ragdoll = Entity{ e, &scene }.GetComponent<RagdollComponent>();
			glm::vec3 hips;
			if (!ragdoll.Active || !RagdollSystem::RootPosition(ragdoll, hips) || !impulseAt(hips, impulse)) continue;
			if (RagdollSystem::Push(ragdoll, hips, impulse)) count++;
		}
		return count;
	}

}
