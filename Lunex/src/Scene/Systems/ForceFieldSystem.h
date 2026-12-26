#pragma once

/**
 * @file ForceFieldSystem.h
 * @brief The force fields of a scene: moves the bodies in them at every step of the physics, and tells the rest (cloth,
 * soft bodies, water, particles, gas, scripts) what they do at a place.
 */

#include "Physics/Fields/ForceField.h"
#include "Scene/Entity.h"
#include "Scene/Systems/PhysicsSystem3D.h"

namespace Lunex {

	class ForceFieldSystem : public ISceneSystem, private PhysicsTick {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode != SceneMode::Paused; }
		const std::string& GetName() const override { return s_Name; }
		// Before the physics and all that moves with it
		SceneSystemPriority GetPriority() const override {
			return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Physics) - 1);
		}

		// The fields as they are now that act on some of `what` (ForceField::Bodies...)
		static ForceFields Gather(Scene& scene, uint32_t what);
		// Those that reach a thing as large as a box, weaker behind something solid. `world`: null, nothing shelters
		static ForceFields For(const ForceFields& fields, uint32_t what, const glm::vec3& min, const glm::vec3& max, btDiscreteDynamicsWorld* world);
		static FieldEffect At(Scene& scene, const glm::vec3& point, uint32_t what = ForceField::All);

	private:
		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;

		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "ForceFieldSystem";
	};

}
