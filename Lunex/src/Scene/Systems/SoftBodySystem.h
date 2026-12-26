#pragma once

/**
 * @file SoftBodySystem.h
 * @brief Soft bodies (SoftBodyComponent).
 *
 * They move in every step of the physics world, before it: each group that may touch (soft bodies next to each
 * other, or that touch the same rigid body) is solved on a worker with copies of the rigid bodies, and what it did to
 * them is given back as velocity. What is drawn is a copy of the mesh that follows the cells of its lattice, and a
 * simple skin stands in the world for rays and characters.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Systems/PhysicsSystem3D.h"

#include <glm/glm.hpp>

#include <memory>
#include <unordered_map>
#include <vector>

class btCollisionObject;

namespace Lunex {

	class SoftShape;
	class SoftBody;
	struct SoftBodyComponent;

	class SoftBodySystem : public ISceneSystem, private PhysicsTick {
	public:
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		PreloadStep OnPreload() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return true; }   // (editing: the cells it will have)
		const std::string& GetName() const override { return s_Name; }
		// After the physics step, before what reads where things are
		SceneSystemPriority GetPriority() const override {
			return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Physics) + 12);
		}

		// ---- While playing. False: it has no body yet ----

		// The moving body itself, for who touches it on its own (cloth). Null: it is not running
		static const SoftBody* BodyIn(const SoftBodyComponent& component);
		static bool Push(SoftBodyComponent& component, const glm::vec3& point, const glm::vec3& impulse, float radius);   // N s
		static bool SetVelocity(SoftBodyComponent& component, const glm::vec3& velocity, const glm::vec3& spin);
		static bool GetVelocity(const SoftBodyComponent& component, glm::vec3& velocity);
		// Adds a velocity to each of its points (SoftBody::Position): what surrounds it (water)
		static void PushPoints(SoftBodyComponent& component, const std::vector<glm::vec3>& change);
		// Pushes all of them away from a point, like PhysicsExplosion does with the rigid ones. How many it moved
		int Blast(const glm::vec3& center, float radius, float force, float upwards);

		struct Status {
			bool Ready = false;          // its shape is made
			bool Possible = true;        // false: nothing can be made of its mesh
			bool Closed = true;          // false: its mesh has holes
			bool Asleep = false;
			int Cells = 0, Points = 0;
			float Mass = 0.0f;           // kg
			float Volume = 1.0f;         // now, times the one at rest
			double Milliseconds = 0.0;   // that making it took
		};
		static Status StatusOf(const SoftBodyComponent& component);
		// The edges of its cells on the surface, in pairs, in the world; and the points that are attached
		static void CellsOf(Scene& scene, Entity entity, std::vector<glm::vec3>& lines, std::vector<glm::vec3>& attached);

		// What touched in the last step
		struct Contact { entt::entity Of{ entt::null }, Other{ entt::null }; glm::vec3 Point{ 0.0f }, Normal{ 0.0f }, Impulse{ 0.0f }; };
		const std::vector<Contact>& Contacts() const { return m_Contacts; }

	private:
		struct Group;

		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;
		void WorldClosing(btDiscreteDynamicsWorld& world) override;

		// Its shape, asked for when it is not there. Null: no mesh
		SoftBodyRuntime* Prepare(entt::entity e, SoftBodyComponent& component);
		void Start(entt::entity e, SoftBodyComponent& component, btDiscreteDynamicsWorld& world);
		void Attach(entt::entity e, SoftBodyComponent& component);
		void Stop(entt::entity e, SoftBodyComponent& component, btDiscreteDynamicsWorld* world);
		void Show(entt::entity e, SoftBodyComponent& component, float behind);
		void OnRemoved(entt::registry& registry, entt::entity e);
		btDiscreteDynamicsWorld* World() const;

		static inline std::string s_Name = "SoftBodySystem";
		SceneContext* m_Context = nullptr;
		bool m_Running = false;
		float m_Ahead = 0.0f, m_Step = 1.0f / 60.0f;     // time the frames have that no step has covered yet
		std::vector<std::weak_ptr<SoftShape>> m_Shapes;
		std::vector<Contact> m_Contacts;
		// How each rigid body that they touch moves by itself: a box on the floor does not fall, whatever its weight
		struct Pull { glm::vec3 Left{ 0.0f }, Acceleration{ 0.0f }; uint64_t Seen = 0; };
		std::unordered_map<const btCollisionObject*, Pull> m_Pulls;
		uint64_t m_Steps = 0;
	};

}
