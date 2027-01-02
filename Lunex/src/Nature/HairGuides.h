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
		bool operator==(const HairGuide&) const = default;
	};

	struct HairGroom {
		std::vector<HairGuide> Guides;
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

	enum class Comb : uint8_t { Comb, Lengthen, Shorten, Smooth, Puff, Flatten };

	struct HairStroke {
		Comb Tool = Comb::Comb;
		float Strength = 0.5f;                                      // 0..1
		std::function<float(const glm::vec3&)> Reaches;             // 0..1, how much the brush touches a point
		std::function<glm::vec3(const glm::vec3&)> Moves;           // Comb: what the brush moved there
		std::vector<float> Lengths;                                 // of each guide, were its Length 1
	};
	// A dab. False: it touched nothing
	bool Brush(HairGroom& groom, const HairStroke& stroke);

}
