#pragma once

/**
 * @file HairFit.h
 * @brief Where guides go on a skin: added and taken out with a brush, and a whole combing put on another head. Plain CPU work.
 */

#include "Hair.h"

#include <functional>
#include <vector>

namespace Lunex::Nature {

	// Places all over a skin, as far from each other as they can be, where guides can go
	struct HairSeats {
		std::vector<glm::vec3> Places, Normals;
		float Apart = 0.0f;                    // about how far each one is from the next, in the space of the mesh
	};
	HairSeats SeatsOf(const HairSkin& skin, int many);

	// Puts out of a skin the points that are in it
	class HairOutside {
	public:
		HairOutside() = default;
		HairOutside(const HairSeats& seats, float margin) : m_Seats(seats.Places, seats.Normals), m_Reach(seats.Apart * 5.0f), m_Margin(margin) {}
		explicit operator bool() const { return !m_Seats.Empty(); }
		glm::vec3 operator()(const glm::vec3& point) const;
	private:
		Nearest m_Seats;
		float m_Reach = 0.0f, m_Margin = 0.0f;
	};

	using HairReach = std::function<float(const glm::vec3& place, const glm::vec3& normal)>;   // 0..1, how much the brush touches it
	// A guide on each seat the brush touches that has none near: as those around it, or as the style says. How many
	int AddGuides(HairGroom& groom, const HairSeats& seats, const HairStyle& style, const HairSkin& skin, const HairReach& reaches);
	int RemoveGuides(HairGroom& groom, const HairReach& reaches);

	// The ball a head is: what is at the top of a skin, as far down as it is wide. In the space of the mesh
	struct HairHead { glm::vec3 Center{ 0.0f }; float Radius = 0.0f; };
	HairHead HeadOf(const HairSkin& skin);
	// What a meter is in a mesh whose head has this radius: models come in meters, centimeters, inches or millimeters
	float LikelyMeter(float radius);

	struct HairPlacement {
		glm::vec3 Move{ 0.0f };                // in times the radius of the head
		glm::vec3 Turn{ 0.0f };                // degrees
		float Size = 1.0f;
		bool operator==(const HairPlacement&) const = default;
	};
	// A combing of another skin (its head, and its meter) on this one: each hair from the nearest point of it, turned with it
	HairGroom Fitted(const HairGroom& groom, const HairHead& from, float meter, const HairSkin& to, const HairPlacement& placed = {});

}
