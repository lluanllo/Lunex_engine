#pragma once

/**
 * @file SoftBodySolver.h
 * @brief Moves soft bodies (SoftLattice) and what they push, one physics step at a time: XPBD in small substeps, with
 * the elasticity of a neo-Hookean solid (Macklin and Müller, 2021), so what it does depends on its material and not on
 * how many cells or substeps it has. No physics world: rigid bodies are copies that the caller reads and writes back.
 */

#include "SoftLattice.h"

#include <glm/gtc/quaternion.hpp>

#include <memory>

namespace Lunex {

	struct SoftMaterial {
		float Young = 20000.0f;        // Pa
		// Below it (0.25 in theory) being a crumb takes less energy than its own shape: pressed hard it would stay crushed
		static constexpr float kLeastPoisson = 0.35f;
		float Poisson = 0.45f;         // the less, the less it widens when squashed; 0.49: it keeps its volume
		float Damping = 1.0f;          // 1/s, of its wobble: not of its flight or its spin
		float Friction = 0.6f;
		float Inflation = 1.0f;        // of its volume at rest
		float Yield = 0.0f;            // strain from which it keeps the dent; 0: it always comes back
		float GravityScale = 1.0f;
		float Thickness = 0.01f;       // gap it keeps to what it touches
		int Substeps = 8;
	};

	// A rigid body during the step
	struct SoftRigid {
		glm::vec3 Position{ 0.0f }, Linear{ 0.0f }, Angular{ 0.0f }, Acceleration{ 0.0f };
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		float InvMass = 0.0f;          // 0: nothing here moves it
		glm::mat3 InvInertia{ 0.0f };  // in the world
		glm::vec3 StartPosition{ 0.0f };
		glm::quat StartRotation{ 1.0f, 0.0f, 0.0f, 0.0f };

		void Begin() { StartPosition = Position; StartRotation = Rotation; }
		glm::vec3 ToStart(const glm::vec3& p) const { return StartPosition + StartRotation * (glm::conjugate(Rotation) * (p - Position)); }
		glm::vec3 FromStart(const glm::vec3& p) const { return Position + Rotation * (glm::conjugate(StartRotation) * (p - StartPosition)); }
		glm::vec3 VelocityAt(const glm::vec3& p) const { return Linear + glm::cross(Angular, p - Position); }
		// How easily a push along `n` at `p` moves that point
		float Ease(const glm::vec3& p, const glm::vec3& n) const {
			if (InvMass == 0.0f) return 0.0f;
			const glm::vec3 arm = glm::cross(p - Position, n);
			return InvMass + glm::dot(arm, InvInertia * arm);
		}
		void Move(float h);
		void Push(const glm::vec3& p, const glm::vec3& displacement, float h);   // kg m: an impulse times the substep
		void Kick(const glm::vec3& p, const glm::vec3& impulse) { Linear += impulse * InvMass; Angular += InvInertia * glm::cross(p - Position, impulse); }
	};

	// Something solid. Where it was when the step began: its rigid body says how it moved since
	class SoftCollider {
	public:
		virtual ~SoftCollider() = default;
		// The way out of it, for a point that came from `before`. False: it does not touch it
		virtual bool Touch(const glm::vec3& before, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const = 0;
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };   // of what it can touch
		int Rigid = 0;                        // in SoftIsland::Rigids
		float Friction = 1.0f;                // times the one of the soft body
		float Inset = 0.0f;            // metres it counts as thinner than it is
	};

	struct SoftIsland;

	class SoftBody {
	public:
		struct Anchor { uint32_t Point = 0; int Rigid = -1; glm::vec3 At{ 0.0f }; };   // -1: fixed at `At` in the world

		SoftBody(std::shared_ptr<const SoftLattice> rest, float mass, const glm::vec3& position, const glm::quat& rotation);

		const SoftLattice& Rest() const { return *m_Rest; }
		SoftMaterial Material;
		std::vector<Anchor> Anchors;                 // Rigid: set for each step
		std::vector<glm::vec3> Position, Velocity;

		float Mass() const { return m_Mass; }
		glm::vec3 SkinPoint(const SoftBinding& skin) const { return SoftLattice::Blend(m_Rest->Cells[skin.Cell], skin.At, [this](uint32_t p) { return Position[p]; }); }
		void Bounds(glm::vec3& lo, glm::vec3& hi) const;

		// Where the mesh as a whole is: its center of mass and how it has turned
		glm::vec3 Center() const;
		glm::quat Turn();
		glm::vec3 LinearVelocity() const;
		float Volume() const;                        // times the one at rest
		float Speed() const;                         // of its points, on average

		void AddVelocity(const glm::vec3& velocity);
		void SetVelocity(const glm::vec3& velocity, const glm::vec3& spin);
		// Impulse (N s) shared by what is within `radius` of a point
		void Push(const glm::vec3& at, const glm::vec3& impulse, float radius);
		// Carries it, as it is, from one place to another
		void Carry(const glm::vec3& from, const glm::quat& turnFrom, const glm::vec3& to, const glm::quat& turnTo);
		void Reset(const glm::vec3& position, const glm::quat& rotation);
		bool Broken() const;                         // not numbers any more

		float Still = 0.0f;                          // seconds it has hardly moved (the caller's)

	private:
		friend struct SoftSolver;
		friend struct SoftIsland;
		friend class SoftProbe;
		std::shared_ptr<const SoftLattice> m_Rest;
		float m_Mass = 1.0f;
		std::vector<float> m_InvMass;
		std::vector<glm::vec3> m_Previous;
		// Of each tetrahedron: dents change it. (The room of three registers)
		struct Element { glm::mat3 InverseRest; float Volume; float Pad[2]; };
		std::vector<Element> m_Elements;
		std::vector<glm::vec4> m_Work;               // positions and 1 / mass, while it is being solved
		glm::quat m_Turn{ 1.0f, 0.0f, 0.0f, 0.0f };
		bool m_Backwards = false;
	};

	// Asks a soft body, as it is now, where its surface is. Good until it moves
	class SoftProbe {
	public:
		// `margin`: how far out of it a point may be and still be answered, metres
		SoftProbe(const SoftBody& body, float margin);
		// The tetrahedron a point is in, or the nearest one; and the surface near it, at rest
		bool Find(const glm::vec3& point, uint32_t& tetra, glm::vec3& at, glm::vec3& normal) const;
		// How far a point has to go, and which way, to be `thickness` out of it. False: it already is
		bool Out(const glm::vec3& point, float thickness, glm::vec3& normal, float& depth) const;

	private:
		const SoftBody& m_Body;
		float m_Margin = 0.0f;
		glm::vec3 m_From{ 0.0f }, m_To{ 0.0f }, m_Step{ 1.0f };
		glm::ivec3 m_Cells{ 1 };
		std::vector<std::vector<uint32_t>> m_Grid;   // cells of the lattice in each cell of a grid of the same size
	};

	// Soft bodies that may meet each other or the same rigid bodies: they move together
	struct SoftIsland {
		struct Member {
			SoftBody* Body = nullptr;
			std::vector<const SoftCollider*> Colliders;
		};
		struct Contact {
			int Member = 0;
			const SoftCollider* Collider = nullptr;    // null: the member `Other`
			int Other = -1;
			glm::vec3 Point{ 0.0f }, Normal{ 0.0f };   // towards the member; where it pushed most
			glm::vec3 Impulse{ 0.0f };                 // N s in the step, on the member
			float Most = 0.0f;
		};
		std::vector<Member> Members;
		std::vector<SoftRigid> Rigids;
		std::vector<Contact> Contacts;                 // of the last step

		void Step(const glm::vec3& gravity, float dt);
	};

}
