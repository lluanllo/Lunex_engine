#pragma once

/**
 * @file WaterSystem.h
 * @brief Lakes, rivers, jets and spills (WaterComponent).
 *
 * Its ground is measured on a worker, again when it changes while editing. While playing, its surface moves in every
 * step of the physics world, before it: each body in it is a cloud of points, those under the surface are pushed up and
 * dragged by the current, and the water gets the opposite. What is drawn is made from the same heights once per frame.
 */

#include "Renderer/Water/WaterSurface.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Systems/PhysicsSystem3D.h"

#include <glm/glm.hpp>

#include <memory>
#include <unordered_map>
#include <vector>

class btRigidBody;
class btCollisionShape;

namespace Lunex {

	class WaterShape;
	struct WaterComponent;

	class WaterSystem : public ISceneSystem, private PhysicsTick {
	public:
		WaterSystem();
		~WaterSystem() override;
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
			return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Physics) + 13);
		}

		// ---- Asking the water ----

		struct Place {
			Entity Of;
			glm::vec3 Surface{ 0.0f };      // straight over or under the point
			glm::vec3 Normal{ 0.0f, 1.0f, 0.0f };
			glm::vec3 Velocity{ 0.0f };     // of the water, m/s
			float Under = 0.0f;             // metres from the point up to the surface: negative over it
			float Depth = 0.0f;             // of the water there
		};
		// The water a point is in or over; when there are several, the highest one. False: none
		bool Find(const glm::vec3& point, Place& place) const;
		// Raises (or sinks) it round a point, metres, with foam 0..1. False: there is no water
		bool Splash(const glm::vec3& point, float radius, float height, float foam);
		// Pushes it away from a point, like PhysicsExplosion does with the bodies
		void Blast(const glm::vec3& center, float radius, float force);

		struct Status {
			bool Ready = false;             // its ground is measured
			bool Curve = true;              // false: a river without a curve
			bool Folds = false;             // it is too wide for its bends
			float Climbs = 0.0f;            // metres that it goes up
			bool Dry = false;               // the ground covers all of it
			int Cells = 0, Bodies = 0;
			float Length = 0.0f;            // metres, of a river or a spill
			float Seconds = 0.0f;           // that a spill takes to get to its end
			double Milliseconds = 0.0;      // of its last step
		};
		static Status StatusOf(const WaterComponent& component);
		// The sheet it is, null for a jet, a spill or while its ground is measured
		static const WaterShape* ShapeOf(const WaterComponent& component);
		// Its outline and its current, in pairs of points of the world
		static void LinesOf(const WaterComponent& component, std::vector<glm::vec3>& outline, std::vector<glm::vec3>& current);

		// ---- What is heard of it ----
		struct Sounding {
			glm::vec3 At{ 0.0f };           // the place of it that is heard most
			float Stream = 0.0f, Rush = 0.0f;   // how much it babbles and how much it roars, 0..1
		};
		static Sounding SoundOf(const WaterComponent& component, const glm::vec3& ear);
		struct Dive { glm::vec3 At{ 0.0f }; float Loud = 0.0f; };
		// What fell into it since the last time
		static std::vector<Dive> TakeDives(const WaterComponent& component);

	private:
		struct Points;

		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;
		void WorldClosing(btDiscreteDynamicsWorld& world) override;

		void Prepare(entt::entity e, WaterComponent& component, bool wait);
		void MoveBodies(btDiscreteDynamicsWorld& world, float dt);
		void MoveSoft(float gravity, float dt);
		void MoveJets(btDiscreteDynamicsWorld& world, float dt);
		void MoveSpills(btDiscreteDynamicsWorld& world, float dt);
		void Show(entt::entity e, WaterComponent& component);
		void ShowJet(entt::entity e, WaterComponent& component);
		void ShowSpill(entt::entity e, WaterComponent& component);
		void OnRemoved(entt::registry& registry, entt::entity e);
		const Points& PointsOf(btRigidBody& body);

		SceneContext* m_Context = nullptr;
		bool m_Running = false;
		double m_Time = 0.0;                // seconds, of its waves
		float m_LookAgain = 0.0f;           // seconds until the ground is compared again (editing)
		std::unordered_map<const btRigidBody*, std::unique_ptr<Points>> m_Points;
		static inline std::string s_Name = "WaterSystem";
	};

}
