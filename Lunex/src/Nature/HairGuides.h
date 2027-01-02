#pragma once

/**
 * @file HairGuides.h
 * @brief A combing of hair (HairGroom): a few hundred guides over the skin, that say which way the hair around each one goes
 * and how long it is. The brushes move the guides and the hair follows the nearest ones, so changing how many hairs there are
 * keeps it. Plain CPU work, any thread. In the space of the mesh, at rest.
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Lunex::Nature {

	inline constexpr int kGuideSteps = 8;

	struct HairGuide {
		glm::vec3 Root{ 0.0f }, Normal{ 0, 1, 0 };
		float Length = 1.0f;                       // times that of the style and its group
		std::array<glm::vec3, kGuideSteps> Ways;   // of each part of it, from the root
		float Gel = 0.0f;                          // 0..1: what has it does not move on its own
		uint8_t Tie = 0;                           // the hair here is gathered in Ties[Tie - 1]. 0: it is loose
		bool operator==(const HairGuide&) const = default;
	};

	enum class Weave : uint8_t { Loose, Braid, Twist, Dreadlock, Bun };

	// Hair gathered at a point, and the tail that leaves from it. In the space of the mesh
	struct HairTie {
		Weave Is = Weave::Loose;
		glm::vec3 Point{ 0.0f }, Out{ 0, 0, -1 };                  // where it is tied, and the way it leaves
		std::array<glm::vec3, 3> Path{};                           // the tail goes through them, from Point
		float Width = 0.02f, Belly = 0.3f, Tip = 0.35f;            // HairWeave.h
		float Turns = 6.0f, Fuzz = 0.1f;
		float Gel = 0.0f;                                          // of the tail
		bool operator==(const HairTie&) const = default;
	};
	inline constexpr size_t kMostTies = 32;

	struct HairGroom {
		std::vector<HairGuide> Guides;
		std::vector<HairTie> Ties;
		float Reach = 0.0f;                        // hair grows only this near to a guide. 0: everywhere
		bool operator==(const HairGroom&) const = default;

		// For the scene file. Reading it back moves things less than anyone sees
		std::string Encoded() const;
		static bool Decode(const std::string& text, HairGroom& groom);
	};

	// The places near a point, by how near they are and how much they look the same way
	class Nearest {
	public:
		Nearest() = default;
		Nearest(std::vector<glm::vec3> places, std::vector<glm::vec3> normals);
		// Up to `most` (8) of them; their shares sum 1. None only when there are no places
		int Find(const glm::vec3& point, const glm::vec3& normal, int most, uint32_t* ids, float* shares) const;
		// The one place closest to a point inside `reach`, -1: none
		int Closest(const glm::vec3& point, float reach) const;
		bool Empty() const { return m_Places.empty(); }
		const std::vector<glm::vec3>& Places() const { return m_Places; }
		const std::vector<glm::vec3>& Normals() const { return m_Normals; }
		float Cell() const { return m_Cell; }

	private:
		glm::ivec3 CellOf(const glm::vec3& p) const;
		std::vector<glm::vec3> m_Places, m_Normals;
		std::vector<uint32_t> m_First, m_Items;
		glm::vec3 m_Low{ 0.0f };
		glm::ivec3 m_Cells{ 0 };
		float m_Cell = 1.0f;
	};

	// The guide a hair would have at a place of the skin
	HairGuide Blend(const HairGroom& groom, const Nearest& guides, const glm::vec3& root, const glm::vec3& normal);
	// Its points, kGuideSteps + 1. `length`: of the hair where Length is 1
	std::array<glm::vec3, kGuideSteps + 1> PointsOf(const HairGuide& guide, float length);

	// Gather: into the tie of the stroke. Let: out of any
	enum class Comb : uint8_t { Comb, Lengthen, Shorten, Smooth, Puff, Flatten, Gel, Wash, Gather, Let, Cut };   // Cut: where the brush passes; Shorten: in proportion

	struct HairStroke {
		Comb Tool = Comb::Comb;
		float Strength = 0.5f;                                      // 0..1
		std::function<float(const glm::vec3&)> Reaches;             // 0..1, how much the brush touches a point
		std::function<glm::vec3(const glm::vec3&)> Moves;           // Comb: what the brush moved there
		std::vector<float> Lengths;                                 // of each guide, were its Length 1
		uint8_t Tie = 0;                                            // Gather: HairGuide::Tie
		std::function<glm::vec3(const glm::vec3&)> Outside;         // where a point that went into the skin comes out (HairOutside). None: only what is at the root counts
	};
	// A dab. False: it touched nothing
	bool Brush(HairGroom& groom, const HairStroke& stroke);

}
