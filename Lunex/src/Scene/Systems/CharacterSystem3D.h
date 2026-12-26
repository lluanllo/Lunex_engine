#pragma once

/**
 * @file CharacterSystem3D.h
 * @brief Moves the characters of the scene (CharacterController3DComponent).
 *
 * A kinematic capsule that collides and slides: stairs up to StepHeight, slopes up to MaxSlopeAngle,
 * moving platforms, and dynamic bodies that it pushes. Scripts and blueprints only say where it wants
 * to go (Move) and when it jumps (Jump); gravity, ground and walls are handled here, before the
 * physics step of the frame.
 *
 * The translation of the entity is the center of the capsule. Characters are not children of other entities.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

#include <glm/glm.hpp>

class btRigidBody;

namespace Lunex {

	struct CharacterController3DComponent;
	class Entity;

	class CharacterSystem3D : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { OnRuntimeStop(); m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return IsPhysicsActiveInMode(mode); }
		const std::string& GetName() const override { return s_Name; }
		// After scripts and blueprints, before the physics step
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Physics) - 10); }

		// Its capsule in the physics world; null while it does not run
		static btRigidBody* BodyOf(CharacterController3DComponent& c);

		// Another height with the feet in the same place. False when something above leaves no room
		static bool SetHeight(Entity entity, float height);
		static void SetVelocity(CharacterController3DComponent& c, const glm::vec3& velocity);

	private:
		void Create(entt::entity e);
		void Destroy(CharacterController3DComponent& c);
		void OnDestroyed(entt::registry& registry, entt::entity e);
		void Step(CharacterController3DComponent& c, glm::vec3& position, float dt);

		SceneContext* m_Context = nullptr;
		bool m_Running = false;
		static inline std::string s_Name = "CharacterSystem3D";
	};

}
