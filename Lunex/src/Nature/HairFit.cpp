#include "stpch.h"
#include "HairFit.h"
#include "Parts/Pieces.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace Lunex::Nature {

	HairSeats SeatsOf(const HairSkin& skin, int many) {
		HairSeats seats;
		HairSkin bare;   // (all of it, whatever its groups say)
		bare.Positions = skin.Positions; bare.Normals = skin.Normals; bare.Indices = skin.Indices;
		const HairGroom even = MakeGroom(HairStyle(), bare, many);
		for (const HairGuide& guide : even.Guides) { seats.Places.push_back(guide.Root); seats.Normals.push_back(guide.Normal); }
		double area = 0.0;
		for (size_t i = 0; i + 2 < skin.Indices.size(); i += 3) {
			const glm::vec3& a = skin.Positions[skin.Indices[i]];
			area += glm::length(glm::cross(skin.Positions[skin.Indices[i + 1]] - a, skin.Positions[skin.Indices[i + 2]] - a)) * 0.5;
		}
		if (!seats.Places.empty()) seats.Apart = static_cast<float>(std::sqrt(area / seats.Places.size()));
		return seats;
	}

	glm::vec3 HairOutside::operator()(const glm::vec3& point) const {
		const int near_ = m_Seats.Closest(point, m_Reach);
		if (near_ < 0) return point;
		const glm::vec3& normal = m_Seats.Normals()[near_];
		const float over = glm::dot(point - m_Seats.Places()[near_], normal);
		return over < m_Margin ? point + normal * (m_Margin - over) : point;
	}

	int AddGuides(HairGroom& groom, const HairSeats& seats, const HairStyle& style, const HairSkin& skin, const HairReach& reaches) {
		const size_t before = groom.Guides.size();
		std::vector<glm::vec3> places, normals;
		for (const HairGuide& guide : groom.Guides) { places.push_back(guide.Root); normals.push_back(guide.Normal); }
		const Nearest around(std::move(places), std::move(normals));
		HairSkin one;                          // (a guide as the style grows it: on a skin that is only its place)
		one.Meter = skin.Meter;
		HairStyle plain = style;
		plain.Groom = nullptr;
		plain.DensityGroup.clear(); plain.LengthGroup.clear();
		for (size_t i = 0; i < seats.Places.size(); i++) {
			const glm::vec3 &place = seats.Places[i], &normal = seats.Normals[i];
			if (reaches(place, normal) <= 0.0f || around.Closest(place, seats.Apart * 0.6f) >= 0) continue;
			HairGuide guide;
			if (around.Closest(place, seats.Apart * 2.5f) >= 0) {
				guide = Blend(groom.Guides.size() == before ? groom : HairGroom{ { groom.Guides.begin(), groom.Guides.begin() + before } }, around, place, normal);
			}
			else {
				const glm::vec3 side = Across(normal), up = glm::cross(normal, side);
				const float size = std::max(seats.Apart, 1e-5f) * 0.01f;
				one.Positions = { place, place + side * size, place + up * size };
				one.Normals.assign(3, normal);
				one.Indices = { 0, 1, 2 };
				const HairGroom grown = MakeGroom(plain, one, 1);
				if (grown.Guides.empty()) continue;
				guide = grown.Guides.front();
			}
			guide.Root = place;
			guide.Normal = normal;
			groom.Guides.push_back(guide);
		}
		return static_cast<int>(groom.Guides.size() - before);
	}

	int RemoveGuides(HairGroom& groom, const HairReach& reaches) {
		return static_cast<int>(std::erase_if(groom.Guides, [&](const HairGuide& guide) { return reaches(guide.Root, guide.Normal) > 0.25f; }));
	}

	float LikelyMeter(float radius) {
		if (!(radius > 0.0f) || (radius > 0.02f && radius < 1.0f)) return 1.0f;   // (a doll, a giant)
		float best = 1.0f, least = FLT_MAX;
		for (const float meter : { 1.0f, 39.37f, 100.0f, 1000.0f })
			if (const float off = std::abs(std::log(radius / meter / 0.11f)); off < least) { least = off; best = meter; }
		return best;
	}

	HairHead HeadOf(const HairSkin& skin) {
		HairHead head;
		if (skin.Positions.empty()) return head;
		std::vector<uint32_t> order;
		// (only what triangles use)
		order = skin.Indices;
		std::sort(order.begin(), order.end());
		order.erase(std::unique(order.begin(), order.end()), order.end());
		if (order.empty()) return head;
		std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return skin.Positions[a].y > skin.Positions[b].y; });
		const float top = skin.Positions[order.front()].y;
		glm::vec2 low(FLT_MAX), high(-FLT_MAX);
		for (const uint32_t v : order) {
			const glm::vec3& p = skin.Positions[v];
			low = glm::min(low, glm::vec2(p.x, p.z)); high = glm::max(high, glm::vec2(p.x, p.z));
			const float wide = ((high.x - low.x) + (high.y - low.y)) * 0.25f, down = top - p.y;
			const glm::vec2 middle = (low + high) * 0.5f;
			head = { { middle.x, p.y, middle.y }, std::max(wide, down) };
			if (down >= wide && down > 1e-6f) break;
		}
		return head;
	}

	HairGroom Fitted(const HairGroom& groom, const HairHead& from, float meter, const HairSkin& to, const HairPlacement& placed) {
		HairGroom out = groom;
		const HairHead head = HeadOf(to);
		if (!(from.Radius > 0.0f) || !(head.Radius > 0.0f) || !(meter > 0.0f) || !(to.Meter > 0.0f)) return out;
		const float size = head.Radius / from.Radius * std::max(placed.Size, 1e-3f);
		const float longer = size * meter / to.Meter;   // (lengths are in meters)
		const glm::quat turn(glm::radians(placed.Turn));
		const auto move = [&](const glm::vec3& p) { return head.Center + placed.Move * head.Radius + turn * (p - from.Center) * size; };
		HairSeats seats = SeatsOf(to, 6000);
		const float apart = seats.Apart;
		const Nearest skin(std::move(seats.Places), std::move(seats.Normals));
		const auto between = [](const glm::vec3& a, const glm::vec3& b) {
			const float d = glm::dot(a, b);
			if (d < -0.9999f) return glm::angleAxis(kPi, Across(a));
			const glm::vec3 c = glm::cross(a, b);
			return glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
		};
		for (HairGuide& guide : out.Guides) {
			const glm::vec3 at = move(guide.Root), normal = turn * guide.Normal;
			uint32_t id;
			float share;
			glm::vec3 place = at, face = normal;
			if (skin.Find(at, normal, 1, &id, &share)) {
				// On the plane of the nearest place: they are not that many
				face = skin.Normals()[id];
				place = at - face * glm::dot(at - skin.Places()[id], face);
				if (glm::distance(place, skin.Places()[id]) > apart) place = skin.Places()[id];
			}
			const glm::quat lean = between(normal, face);
			for (int i = 0; i < kGuideSteps; i++) guide.Ways[i] = Unit(glm::slerp(glm::quat(1, 0, 0, 0), lean, 1.0f - 0.6f * i / (kGuideSteps - 1)) * (turn * guide.Ways[i]), face);
			guide.Root = place;
			guide.Normal = face;
			guide.Length *= longer;
		}
		for (HairTie& tie : out.Ties) {
			tie.Point = move(tie.Point);
			tie.Out = Unit(turn * tie.Out, tie.Out);
			for (glm::vec3& p : tie.Path) p = turn * p * size;
			tie.Width *= size;
		}
		out.Reach *= size;
		return out;
	}

}
