#pragma once

/**
 * @file DestructionSystem.h
 * @brief Objects that break (DestructibleComponent).
 *
 * Until something separates, the object is the one of always: its mesh and its body. A hit (a contact with an impulse,
 * a script, an explosion) cuts links between its pieces (PieceGraph). When a group of them is left alone, the
 * body is replaced: what still hangs from its anchors is one static body, and every loose group a dynamic one with the
 * speed it had. All of them are drawn as one mesh with a matrix for each piece (MeshPieces).
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Systems/PhysicsSystem3D.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

class btCollisionObject;
class btRigidBody;

namespace Lunex {

	class FracturePattern;
	struct DestructibleComponent;

	class DestructionSystem : public ISceneSystem, private PhysicsTick {
	public:
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		PreloadStep OnPreload() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return true; }   // (editing: the pieces it will have)
		const std::string& GetName() const override { return s_Name; }
		// After the physics step, before what reads where things are
		SceneSystemPriority GetPriority() const override {
			return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Physics) + 10);
		}

		// ---- While playing ----

		// An impulse (N s) at a point of the world. False: it is not destructible, or physics is not running
		bool Hit(Entity entity, const glm::vec3& point, const glm::vec3& impulse);
		// Breaks what is inside: `impulse` (N s for each square metre) at the center, less towards `radius`. Also throws
		// the loose pieces. How many pieces it moved
		int Blast(const glm::vec3& center, float radius, float impulse, float upwards = 0.0f);
		// All its links at once
		bool Shatter(Entity entity);

		// What broke of it, to take it to another machine: a bit for each link that was cut, and the last hit. Both cut
		// it in the same pieces (the same mesh, number of pieces and seed)
		struct Damage {
			std::vector<uint8_t> Cut;
			glm::vec3 Point{ 0.0f }, Impulse{ 0.0f };
			float Radius = 0.0f;
		};
		bool GetDamage(Entity entity, Damage& out) const;   // false: it is whole
		void SetDamage(Entity entity, const Damage& damage);

		struct Status {
			bool Ready = false;         // its pieces are made
			bool Broken = false;
			int Pieces = 0, Links = 0;
			int Holding = 0;            // pieces still in place (or in the largest part of one that moves)
			int Loose = 0;              // pieces that move on their own
			double Milliseconds = 0.0;  // that cutting it took
			bool Closed = true;         // false: its mesh has holes
			float Mass = 0.0f;          // kg, of all of it
		};
		static Status StatusOf(const DestructibleComponent& component);
		// The lines its cuts draw on it, in pairs, in the space of the entity without its scale; null: not made
		static const std::vector<glm::vec3>* CracksOf(const DestructibleComponent& component);

	private:
		struct Contact;

		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;
		void AfterStep(btDiscreteDynamicsWorld& world, float dt) override;
		void WorldClosing(btDiscreteDynamicsWorld& world) override;

		// Its pieces, asked for when they are not there. Null: no mesh
		DestructionRuntime* Prepare(entt::entity e, DestructibleComponent& component);
		void Settle(float dt);
		bool Strike(entt::entity e, const Contact& contact);
		void Separate(entt::entity e, DestructibleComponent& component, const Contact* contact, float used);
		void Open(entt::entity e, DestructibleComponent& component, btDiscreteDynamicsWorld& world);
		void Regroup(entt::entity e, DestructibleComponent& component, btDiscreteDynamicsWorld& world, std::vector<int>* loosened);
		void Retire(DestructibleComponent& component, btDiscreteDynamicsWorld& world, float dt);
		void Show(entt::entity e, DestructibleComponent& component, bool forced);
		void Preview(entt::entity e, DestructibleComponent& component);
		void Announce(entt::entity e, const DestructibleComponent& component, const glm::vec3& point, int loosened);
		void OnRemoved(entt::registry& registry, entt::entity e);
		btDiscreteDynamicsWorld* World() const;

		static inline std::string s_Name = "DestructionSystem";
		SceneContext* m_Context = nullptr;
		bool m_Running = false;

		std::vector<std::weak_ptr<FracturePattern>> m_Patterns;
		struct Speed { glm::vec3 Linear{ 0.0f }, Angular{ 0.0f }; };
		std::vector<Speed> m_Before;                  // of every body before the substep, by its index in the world
		std::vector<const btRigidBody*> m_Gone;       // taken out in this substep
		struct Event { entt::entity Of{ entt::null }; std::string Effect; glm::vec3 Point{ 0.0f }; int Loosened = 0; };
		std::vector<Event> m_Events;                  // told after the step: a prefab may bring bodies
	};

}
