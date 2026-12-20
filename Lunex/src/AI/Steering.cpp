#include "stpch.h"
#include "Steering.h"

#include "Physics/Components/RigidBodyComponent.h"
#include "Physics/PhysicsQuery.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::AI::Steering {

	namespace {
		CharacterController3DComponent* Character(Entity e) { return e && e.HasComponent<CharacterController3DComponent>() ? &e.GetComponent<CharacterController3DComponent>() : nullptr; }

		RigidBodyComponent* DynamicBody(Entity e) {
			if (!e || !e.HasComponent<Rigidbody3DComponent>()) return nullptr;
			auto& rb = e.GetComponent<Rigidbody3DComponent>();
			return rb.Type == Rigidbody3DComponent::BodyType::Dynamic ? static_cast<RigidBodyComponent*>(rb.RuntimeBody) : nullptr;
		}

		float Heading(const glm::vec3& d) { return std::atan2(-d.x, -d.z); }   // (-Z is forward)
	}

	glm::vec3 PositionOf(Scene& scene, Entity entity) { return entity ? glm::vec3(scene.GetWorldTransform(entity)[3]) : glm::vec3(0.0f); }

	bool Walks(Entity entity) { return Character(entity) || DynamicBody(entity); }

	float DistanceTo(Scene& scene, Entity self, const glm::vec3& point, bool flat) {
		glm::vec3 d = point - PositionOf(scene, self);
		if (flat || Walks(self)) d.y = 0.0f;
		return glm::length(d);
	}

	void Move(Scene& scene, Entity self, const glm::vec3& to, float speed, bool flat, float dt) {
		if (!self || dt <= 0.0f) return;
		glm::vec3 d = to - PositionOf(scene, self);
		if (flat || Walks(self)) d.y = 0.0f;
		const float left = glm::length(d);
		if (left < 1e-5f) return;
		d /= left;
		CharacterController3DComponent* character = Character(self);
		if (speed <= 0.0f) speed = OwnSpeed(self);
		speed = std::min(speed, left / dt);   // (not past it)
		if (character) character->MoveInput = d * speed;
		else if (RigidBodyComponent* body = DynamicBody(self)) {
			body->Activate();
			body->SetLinearVelocity({ d.x * speed, body->GetLinearVelocity().y, d.z * speed });
		}
		else {
			glm::vec3 step = d * (speed * dt);
			if (Entity parent = scene.GetParent(self)) step = glm::vec3(glm::inverse(scene.GetWorldTransform(parent)) * glm::vec4(step, 0.0f));
			self.GetComponent<TransformComponent>().Translation += step;
		}
	}

	void Halt(Entity self) {
		if (auto* character = Character(self)) character->MoveInput = glm::vec3(0.0f);
		else if (RigidBodyComponent* body = DynamicBody(self)) body->SetLinearVelocity({ 0.0f, body->GetLinearVelocity().y, 0.0f });
	}

	float OwnSpeed(Entity self) { const auto* character = Character(self); return character ? character->MoveSpeed : 3.0f; }

	float TurnTo(Scene& scene, Entity self, const glm::vec3& point, float degreesPerSecond, float dt) {
		const glm::mat4 world = scene.GetWorldTransform(self);
		const glm::vec3 to = point - glm::vec3(world[3]), forward = -glm::vec3(world[2]);
		if (to.x * to.x + to.z * to.z < 1e-8f) return 0.0f;
		const float left = std::remainder(Heading(to) - Heading(forward), glm::two_pi<float>());
		const float most = glm::radians(std::max(degreesPerSecond, 0.0f)) * dt, turn = std::clamp(left, -most, most);
		glm::vec3& rotation = self.GetComponent<TransformComponent>().Rotation;
		if (std::abs(rotation.x) < 1e-4f && std::abs(rotation.z) < 1e-4f) rotation.y = std::remainder(rotation.y + turn, glm::two_pi<float>());
		else rotation = glm::eulerAngles(glm::angleAxis(turn, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::quat(rotation));
		return glm::degrees(std::abs(left - turn));
	}

	bool Sees(Scene& scene, Entity self, Entity target, const Sight& sight) {
		if (!self || !target) return false;
		const glm::mat4 world = scene.GetWorldTransform(self);
		const glm::vec3 eyes = glm::vec3(world[3]) + glm::normalize(glm::quat_cast(glm::mat3(glm::normalize(glm::vec3(world[0])), glm::normalize(glm::vec3(world[1])), glm::normalize(glm::vec3(world[2]))))) * sight.Eyes;
		const glm::vec3 d = PositionOf(scene, target) - eyes;
		const float distance = glm::length(d);
		if (sight.Range > 0.0f && distance > sight.Range) return false;
		if (distance < 1e-4f) return true;
		const float facing = glm::dot(d / distance, -glm::normalize(glm::vec3(world[2])));
		if (sight.Angle < 360.0f && glm::degrees(std::acos(std::clamp(facing, -1.0f, 1.0f))) > sight.Angle * 0.5f) return false;
		PhysicsQuery::Filter filter;
		filter.Layers = sight.Blockers;
		filter.Ignore = self;
		const auto hits = PhysicsQuery::Cast(scene, {}, eyes, d, distance, filter);
		if (hits.empty()) return true;
		// The target itself, or a part of it
		for (Entity e = hits[0].Target; e; e = scene.GetParent(e)) if (e == target) return true;
		return false;
	}

}
