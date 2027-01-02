#pragma once

/**
 * @file HairChains.h
 * @brief How hair moves: some of it (strands) are chains of points held by the skin, and the rest goes with the nearest ones,
 * as a skinned mesh goes with its bones. A chain wants the shape it was grown or combed with, and gravity, the wind and what it
 * touches take it out of it. Plain CPU work, one thread at a time for each HairChains.
 *
 * In each step the head takes part of the hair with it, each chain moves on its own, and then its springs and its lengths are
 * solved exactly, all its parts at once (a tridiagonal system for each). Its speed is what comes out of that, and what it touches
 * only takes from it: hair gets its energy from the head, gravity, the wind and what hits it, and from nothing else. Chains that
 * grew side by side drag and hold each other (Together), so it moves as a head of hair and not each one on its own.
 */

#include "HairGuides.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Nature {

	struct HairPhysics {
		bool On = false;
		int Strands = 96;
		int Joints = 8;               // parts of each one
		float Stiffness = 0.35f;      // how much it wants its shape, 0..1
		float Damping = 0.35f;
		float Gravity = 1.0f;         // times that of the scene
		float Wind = 1.0f;
		bool Collide = true;          // with the skin, the body of who wears it and the bodies of the scene
		float Follow = 0.5f;          // how much of what the head moves takes it at once, 0..1. The rest is its inertia
		float Together = 0.5f;        // how much the strands side by side go together, 0..1
		// What does not move: 1 goes with the head as one thing with it (hair gel). At the root and at the tip, times its group
		float HoldRoot = 0.0f, HoldTip = 0.0f;
		std::string HoldGroup;
		bool HoldInvert = false;
		bool operator==(const HairPhysics&) const = default;
	};

	inline constexpr int kMostHairStrands = 256, kMostHairJoints = 12;

	// The chains as they grew, in the space of the mesh. The matrices of a palette: those of the skin first (or one that
	// moves nothing), then Joints for each strand: of its points but the first
	struct HairRig {
		struct Strand {
			glm::vec3 Normal{ 0, 1, 0 };
			std::array<glm::ivec4, 2> Bones{};      // of the skin at its root
			std::array<glm::vec4, 2> Weights{};
			float Hold = 1.0f;                      // of its group: times HoldRoot and HoldTip
			float Gel = 0.0f;                       // put on it by hand (HairGuide::Gel): it holds besides that
			float Width = 0.0f;                     // of the tail or the lock it is: what it touches, it touches from here
			bool Whole = false;                     // its hairs turn with it, as one thing
			bool Tied = false;                      // a tail: it goes with no other
		};
		// A part of the body of who wears it, in the space of the mesh, that goes with a bone
		struct Limb { int Bone = 0; glm::vec3 A{ 0.0f }, B{ 0.0f }; float Radius = 0.05f; };
		int Joints = 0;
		std::vector<Limb> Limbs;
		std::vector<std::pair<int, int>> Tails;     // a tie, and the strand of its tail. They come after the others
		int TailOf(int tie) const { for (const auto& [of, strand] : Tails) if (of == tie) return strand; return -1; }
		std::vector<Strand> Strands;
		std::vector<glm::vec3> Points;              // Joints + 1 of each
		std::vector<glm::vec3> Skin, SkinNormals;   // points all over it, to stay out
		int Matrices() const { return static_cast<int>(Strands.size()) * Joints; }
	};

	struct HairForces {
		glm::vec3 Gravity{ 0, -9.81f, 0 };
		glm::vec3 Wind{ 0.0f };                     // m/s
		float Time = 0.0f;
		// Takes a point out of what it went into on its way from `before`
		std::function<void(const glm::vec3& before, glm::vec3& point)> Collide;
		std::vector<glm::mat4> Limbs;               // for each of the rig, from the space of the mesh to the world
	};

	class HairChains {
	public:
		explicit HairChains(std::shared_ptr<const HairRig> rig);

		// `roots`: for each strand, from the space of the mesh to the world. The first time, and after a jump, it is as it grew
		void Step(const HairPhysics& how, const std::vector<glm::mat4>& roots, const HairForces& forces, float dt);
		// One matrix for each joint, from the space of the mesh at rest to the world: turned as the skin is, and moved as much as the
		// joint. (Turned as the hair is, those that are far from their strand would wave at each of its joints. Only tails and locks are)
		void Matrices(std::vector<glm::mat4>& out) const;
		void Reset() { m_Started = false; }
		const std::vector<glm::vec3>& Points() const { return m_Points; }
		const HairRig& Rig() const { return *m_Rig; }

	private:
		// Two points of different strands that grew side by side
		struct Pair { uint32_t A, B; float Apart, Share; };
		// A strand in one step
		struct Frame { glm::vec3 Root; glm::quat Turn; glm::mat3 Now, Back; };
		void Together(const HairPhysics& how, float h);

		std::shared_ptr<const HairRig> m_Rig;
		Nearest m_Skin;
		std::vector<glm::vec3> m_Points, m_Speeds, m_Moved;
		std::vector<float> m_Room;                  // how far out of the skin each point was at rest
		std::vector<float> m_LimbRoom;              // and how far from the axis of each limb
		std::vector<Pair> m_Pairs;
		std::vector<float> m_Apart;                 // of each pair, as its roots are now
		std::vector<glm::mat4> m_Roots;             // of the last step
		std::vector<std::array<glm::vec3, 2>> m_Limbs;
		bool m_Started = false;
	};

}
