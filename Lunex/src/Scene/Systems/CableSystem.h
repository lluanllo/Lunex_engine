#pragma once

/**
 * @file CableSystem.h
 * @brief The cables of a scene (CableComponent): their shape while editing; in Play and Simulate the rope moves with its
 * ends, the wind and what it touches, and holds the bodies tied to it.
 *
 * The rope is simulated in world space after the physics step; what it does to bodies goes in every step of the physics.
 * A rope that lies still and whose ends do not move costs nothing but that check.
 */

#include "Physics/Cable/CableRope.h"
#include "Scene/Components/CableComponent.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Systems/PhysicsSystem3D.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <memory>
#include <vector>

namespace Lunex {

	class ForceFields;

	struct CableRuntime {
		CableRope Rope, Other;                   // Other: from the cut to its end
		bool Cut = false;
		float Length = 0.0f;
		Ref<Model> Shown;                        // its tube
		std::vector<glm::vec3> DrawnPoints;
		size_t DrawnCount[2] = {};               // points of each part, as the triangles were made
		int DrawnSides = 0;
		glm::vec4 Look{ 0.0f };                  // what its rest shape was made with
		glm::vec2 DrawnLook{ 0.0f };             // its radius and tile, as drawn
		glm::mat4 DrawnFrom{ 0.0f };
		glm::vec3 From{ 0.0f }, To{ 0.0f };      // of its last step
		bool HeldFrom = true, HeldTo = true;     // in its last step
		float Still = 0.0f;                      // seconds
	};

	class CableSystem : public ISceneSystem, private PhysicsTick {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }   // after the physics
		bool IsActiveInMode(SceneMode mode) const override { return IsPhysicsActiveInMode(mode) || mode == SceneMode::Edit; }

		// Where its ends are held, in the world. False: that entity is not in the scene any more
		static bool Ends(Scene& scene, Entity entity, glm::vec3& from, glm::vec3& to);
		// Its length: as it runs, or as it would be
		static float LengthOf(Scene& scene, Entity entity);
		// The points of its line in the world, from its beginning (as it hangs when it is not running)
		static std::vector<glm::vec3> LineOf(Scene& scene, Entity entity);
		// Winds it in or lets it out, while it runs too
		static void SetLength(CableComponent& cable, float metres);
		// Speed for the rope near a place (blasts, shots). A cut: CableComponent::CutRequested
		static void Push(CableComponent& cable, const glm::vec3& at, const glm::vec3& speed, float radius);
		// The first place of it that a ray meets, nearer than `distance`. `at`: the part of its length, 0 to 1
		static bool Meets(const CableComponent& cable, const glm::vec3& from, const glm::vec3& direction, float& distance, float& at);
		// A hand on its nearest point; MoveHeld: false when there is none any more
		static bool Hold(CableComponent& cable, const glm::vec3& point);
		static bool MoveHeld(CableComponent& cable, const glm::vec3& to, glm::vec3& at);
		static void LetGo(CableComponent& cable);
		static void Blast(CableComponent& cable, const glm::vec3& from, float radius, float speed);

	private:
		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;
		void Show(entt::entity e, CableComponent& cable);
		void Simulate(entt::entity e, CableComponent& cable, const ForceFields& fields, float dt);

		static inline std::string s_Name = "CableSystem";
		SceneContext* m_Context = nullptr;
	};

}
