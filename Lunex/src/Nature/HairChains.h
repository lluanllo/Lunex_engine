#pragma once

/**
 * @file HairChains.h
 * @brief How hair moves: some of it (strands) are chains of points held by the skin, and the rest goes with the nearest ones,
 * as a skinned mesh goes with its bones. A chain wants the shape it was grown or combed with, and gravity, the wind and what it
 * touches take it out of it. Plain CPU work, one thread at a time for each HairChains.
 */

#include "HairGuides.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace Lunex::Nature {

	struct HairPhysics {
		bool On = false;
		int Strands = 64;
		int Joints = 6;               // parts of each one
		float Stiffness = 0.35f;      // how much it wants its shape, 0..1
		float Damping = 0.35f;
		float Gravity = 1.0f;         // times that of the scene
		float Wind = 1.0f;
		bool Collide = true;          // with the skin and with the bodies of the scene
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
		};
		int Joints = 0;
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
	};

	class HairChains {
	public:
		explicit HairChains(std::shared_ptr<const HairRig> rig);

		// `roots`: for each strand, from the space of the mesh to the world. The first time, and after a jump, it is as it grew
		void Step(const HairPhysics& how, const std::vector<glm::mat4>& roots, const HairForces& forces, float dt);
		// One matrix for each joint, from the space of the mesh at rest to the world: turned as the skin is, and moved as much as the
		// joint. (Turned as the hair is, those that are far from their strand would wave at each of its joints)
		void Matrices(std::vector<glm::mat4>& out) const;
		void Reset() { m_Started = false; }
		const std::vector<glm::vec3>& Points() const { return m_Points; }
		const HairRig& Rig() const { return *m_Rig; }

	private:
		std::shared_ptr<const HairRig> m_Rig;
		Nearest m_Skin;
		std::vector<glm::vec3> m_Points, m_Speeds;
		std::vector<float> m_Room;                  // how far out of the skin each point was at rest
		std::vector<glm::mat4> m_Roots;             // of the last step
		bool m_Started = false;
	};

}
