#pragma once

/**
 * @file LooseGroundSystem.h
 * @brief Snow, sand, ash and mud (LooseGroundComponent).
 *
 * Its ground is measured on a worker, and again when it changes: what loses its support falls. While playing it moves in
 * every step of the physics world, before it: bodies sink until it holds them, by a constraint that is solved with the
 * rest of their contacts, and characters walk on what is hard enough under it. What is drawn is a mesh for each tile,
 * made again only where something changed.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "Scene/Systems/PhysicsSystem3D.h"

#include <glm/glm.hpp>

#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

class btRigidBody;

namespace Lunex {

	struct LooseGroundComponent;
	struct ParticleSystemComponent;
	struct Skeleton;

	class LooseGroundSystem : public ISceneSystem, private PhysicsTick {
	public:
		LooseGroundSystem();
		~LooseGroundSystem() override;
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		PreloadStep OnPreload() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return true; }   // (it is seen while editing)
		const std::string& GetName() const override { return s_Name; }
		// After everything the physics step moves
		SceneSystemPriority GetPriority() const override {
			return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Physics) + 14);
		}

		struct Place {
			Entity Of;
			glm::vec3 Surface{ 0.0f };      // straight over or under the point
			float Thick = 0.0f;             // metres of it there
			float Firm = 0.0f;              // height of the world at which it holds a person
		};
		// What a point is on, in or under; when there are several, the highest one. False: none
		bool Find(const glm::vec3& point, Place& place);
		// Makes a hole, metres. Cubic metres that came out
		float Dig(const glm::vec3& point, float radius, float depth);
		// Adds cubic metres (negative: takes them away). False: there is none under the point
		bool Pour(const glm::vec3& point, float radius, float volume);
		void Blast(const glm::vec3& center, float radius, float force);

		struct Status {
			bool Ready = false;             // its ground is measured
			bool NoGround = false;          // there is none within its reach
			int Cells = 0, Triangles = 0, Bodies = 0, Awake = 0, Tiles = 0;
			int Flying = 0, Lying = 0;      // lumps
			float Cell = 0.0f;              // metres: a large one uses larger cells than asked for
			double Milliseconds = 0.0;      // of its last step
		};
		static Status StatusOf(const LooseGroundComponent& component);
		// What flies out of each: ParticleSystem moves and draws them as its own
		static ParticleSystemComponent* DustOf(const LooseGroundComponent& component);

	private:
		struct Body;
		struct Walker;

		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;
		void AfterStep(btDiscreteDynamicsWorld& world, float dt) override;
		void WorldClosing(btDiscreteDynamicsWorld& world) override;

		void Prepare(entt::entity e, LooseGroundComponent& component, bool wait);
		void MoveBodies(btDiscreteDynamicsWorld& world, entt::entity e, LooseGroundComponent& component, float dt);
		void Drift(btDiscreteDynamicsWorld& world, const LooseGroundComponent& component, const ForceFields& winds, float dt);
		void Walk(float dt);
		void Show(entt::entity e, LooseGroundComponent& component);
		void LetGo();
		void OnRemoved(entt::registry& registry, entt::entity e);

		SceneContext* m_Context = nullptr;
		bool m_Running = false;
		float m_LookAgain = 0.0f;           // seconds until the ground is compared again
		std::unordered_map<const btRigidBody*, std::unique_ptr<Body>> m_Bodies;
		std::vector<Body*> m_Held;          // those with a constraint in this step
		std::unordered_map<entt::entity, Walker> m_Walkers;
		static inline std::string s_Name = "LooseGroundSystem";
	};

}
