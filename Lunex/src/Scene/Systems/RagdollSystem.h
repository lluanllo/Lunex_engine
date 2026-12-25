#pragma once

/**
 * @file RagdollSystem.h
 * @brief Ragdolls (RagdollComponent): the skeleton of a skinned mesh as capsules joined by cone-twist joints.
 *
 * Runs after the animation has sampled the pose of the frame. At rest the capsules are kinematic and follow
 * that pose (hit boxes). When the ragdoll turns on they become dynamic with the speed the animation gave
 * them, the joints are made around the pose of that moment, and the bodies write the pose back (bones that
 * ride on a part, like the fingers, keep their animated pose). Turning it off fades back to the animation.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

#include <glm/glm.hpp>

#include <string>

class btCollisionObject;

namespace Lunex {

	struct RagdollComponent;
	class Entity;

	class RagdollSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { OnRuntimeStop(); m_Context = nullptr; }
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return IsPhysicsActiveInMode(mode); }
		const std::string& GetName() const override { return s_Name; }
		// After the animation has sampled the pose of the frame
		SceneSystemPriority GetPriority() const override {
			return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Animation) + 50);
		}

		// An impulse (N s) on the part nearest to a point of the world; false when physics is not moving it
		static bool Push(RagdollComponent& ragdoll, const glm::vec3& point, const glm::vec3& impulse);
		// Where its root part (the hips) is in the world; false when it has no bodies yet
		static bool RootPosition(const RagdollComponent& ragdoll, glm::vec3& out);
		// The bone a body of its ragdoll follows; empty when the body is not one of them
		static std::string BoneOf(Entity entity, const btCollisionObject* body);

	private:
		static inline std::string s_Name = "RagdollSystem";
		SceneContext* m_Context = nullptr;
	};

}
