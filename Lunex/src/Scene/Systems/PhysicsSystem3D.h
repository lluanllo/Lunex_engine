#pragma once

/**
 * @file PhysicsSystem3D.h
 * @brief 3D Physics system using Bullet3
 * 
 * Handles all 3D physics simulation for the scene.
 */

#include "Physics/BodyHold.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Core/Core.h"

#include <glm/glm.hpp>
#include <memory>
#include <unordered_map>
#include <vector>

#include "Physics/MeshShapes.h"

class btRigidBody;
class btTransform;
class btDiscreteDynamicsWorld;

namespace Lunex {

	class TerrainShape;
	struct TransformComponent;
	struct Rigidbody3DComponent;

	/**
	 * @struct Physics3DSettings
	 * @brief Configuration for 3D physics simulation
	 */
	struct Physics3DSettings {
		glm::vec3 Gravity = { 0.0f, -9.81f, 0.0f };
		float FixedTimestep = 1.0f / 60.0f;
		int MaxSubsteps = 30;
		bool EnableCCD = false;
		float MaxVelocity = 50.0f;
	};

	// Who else works with the physics world while it moves (DestructionSystem, SoftBodySystem, PhysicsGrab)
	class PhysicsTick {
	public:
		virtual ~PhysicsTick() = default;
		// Every substep. AfterStep, the last one that came first: the contacts have their impulses; bodies may be added and removed
		virtual void BeforeStep(btDiscreteDynamicsWorld& world, float dt) {}
		virtual void AfterStep(btDiscreteDynamicsWorld& world, float dt) {}
		// The world is about to go: take out what is yours
		virtual void WorldClosing(btDiscreteDynamicsWorld& world) {}
	};

	/**
	 * @class PhysicsSystem3D
	 * @brief Scene system for 3D physics simulation using Bullet3
	 */
	class PhysicsSystem3D : public ISceneSystem {
	public:
		PhysicsSystem3D() = default;
		~PhysicsSystem3D() override;

		// ========== ISceneSystem Interface ==========
		
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		
		PreloadStep OnPreload() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		
		void OnUpdate(Timestep ts, SceneMode mode) override;
		void OnFixedUpdate(float fixedDeltaTime) override;
		
		void OnSceneEvent(const SceneSystemEvent& event) override;
		
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Physics; }
		
		bool IsActiveInMode(SceneMode mode) const override {
			return IsPhysicsActiveInMode(mode);
		}
		
		// ========== Physics3D Specific API ==========
		
		/**
		 * @brief Get physics settings
		 */
		const Physics3DSettings& GetSettings() const { return m_Settings; }
		struct Making;
		std::shared_ptr<Making> m_Making;                              // the shapes a worker is making (OnPreload)
		std::vector<std::shared_ptr<btCollisionShape>> m_Shapes;      // made by OnPreload, until the bodies take them
		bool m_Preloaded = false;
		std::unordered_map<entt::entity, std::shared_ptr<TerrainShape>> m_Terrains;   // of the bodies that are one
		
		/**
		 * @brief Update physics settings
		 */
		void SetSettings(const Physics3DSettings& settings);
		
		/**
		 * @brief Check if physics is initialized
		 */
		bool IsInitialized() const { return m_Initialized; }
		// Scripts start before the bodies exist: the first query of a Start makes them
		void EnsureStarted(SceneMode mode) { if (!m_Initialized) OnRuntimeStart(mode); }

		void AddTick(PhysicsTick* tick);
		void RemoveTick(PhysicsTick* tick);
		// Takes the body of an entity out of the world for the rest of the run: others stand for it now (its pieces)
		void ReplaceBody(entt::entity e);
		// The entities that somebody is moving by hand while it runs (the gizmo of the editor), all of them each time. Their
		// bodies, moving or not, go where the entity is put and push what they meet; the ones left out are let go: they are
		// what they were, still
		void SetCarried(const std::vector<entt::entity>& entities);
		
		// The body of an entity while the physics run, and where the entity is by it (the body is at the center of its
		// collider). Null: it has none
		btRigidBody* BodyOf(entt::entity e, btTransform& place) const;

	private:
		// ========== Internal Methods ==========
		
		void InitializePhysics();
		void ShutdownPhysics();
		
		void CreateRigidBodies();
		void CreateBodyFor(entt::entity e);
		// What the shape of a body made from a model asset is made from. False: another kind of collider
		bool MeshShapeOf(entt::entity e, MeshShapes::Key& key);
		void CreatePendingBodies();
		// The colliders of the terrains whose ground changed; what lay on it moves again
		void FollowTerrains();
		static void DestroyBody(struct Rigidbody3DComponent& rb3d);
		void OnRigidbodyDestroyed(entt::registry& registry, entt::entity e);
		// Joints (JointComponent): created when both bodies exist, removed when they break
		void CreatePendingJoints();
		void UpdateBrokenJoints();
		void DestroyJoint(struct JointComponent& joint);
		void DestroyJointsOf(entt::entity e);
		void OnJointDestroyed(entt::registry& registry, entt::entity e);
		void SolveRopes(float dt);          // every physics substep
		void* BodyOf(uint64_t uuid) const;  // btRigidBody

		void SyncTransformsFromPhysics();
		void SyncChildrenFromPhysics(const std::vector<entt::entity>& children);
		TransformComponent TrackedPose(entt::entity e, const Rigidbody3DComponent& rb3d) const;
		void RememberPose(entt::entity e, Rigidbody3DComponent& rb3d) const;
		bool HasParent(entt::entity e) const;
		void PushTransformsToPhysics();
void ClampVelocities();
		void CleanupRuntimeBodies();
		
	private:
		static inline std::string s_Name = "PhysicsSystem3D";
		
		SceneContext* m_Context = nullptr;
		Physics3DSettings m_Settings;
		
		bool m_Initialized = false;
		// Entities by UUID, rebuilt once per frame while there are joints
		std::unordered_map<uint64_t, entt::entity> m_JointLookup;
		float m_TimeAccumulator = 0.0f;
		std::vector<PhysicsTick*> m_Ticks;
		std::unordered_map<entt::entity, CarriedBody> m_Carried;
	};

} // namespace Lunex
