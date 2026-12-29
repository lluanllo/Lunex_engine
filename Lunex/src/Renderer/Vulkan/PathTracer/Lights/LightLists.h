#pragma once

/**
 * @file LightLists.h
 * @brief Which punctual lights can reach a point anywhere in the scene (camera, bounces, air): the box
 * that the lights reach, cut in 4 x 4 x 4 cells again and again where many of them overlap. Every leaf
 * lists the lights that touch it; directional lights are in all of them, first. Past the box only those.
 * It does not follow the camera, so it is made again only when a light moves or changes. One that moves is listed
 * with some room around it, and the lists stay until it leaves it.
 * Read by lib/light_lists.glsl (assets/shaders/vulkan/pathtracer). No Vulkan here: Lunex-Tests runs it.
 */

#include "Renderer/Lighting/LightClusters.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex::PathTrace {

	// A list longer than this is looked at in part (LIGHTS_LOOKED of light_lists.glsl). A scene with no more
	// lights has no lists: every point looks at all of them
	constexpr uint32_t kLightsLooked = 16;

	struct ListedLight {
		LightReach Reach;                         // (Nothing: in no list)
		glm::vec3 Direction{ 0.0f, -1.0f, 0.0f }; // of a spot light
		float CosCone = -1.0f;                    // cosine of the angle where its light ends (-1: all around)
		float Power = 0.0f;                       // luminance: in a list that is looked at in part, the strongest go first
	};

	class LightLists {
	public:
		// Lights by their index in the shaders' list. False: the lists it has are still good for them
		bool Update(const std::vector<ListedLight>& lights);

		// What the shaders read. Eight words: corner of the box (floats), entry of the outside, 1 / size of the
		// box (floats), entry of the box. An entry: top bit set, where its 64 children are; else the first index
		// of its list (20 bits) and how many (11 bits). Never empty
		const std::vector<uint32_t>& GetData() const { return m_Data; }
		uint32_t GetVersion() const { return m_Version; }

		// The entry a point falls in, as the shaders find it (tests)
		uint32_t Find(const glm::vec3& p) const;
		static uint32_t FirstOf(uint32_t entry) { return entry & 0xFFFFFu; }
		static uint32_t CountOf(uint32_t entry) { return entry >> 20; }

	private:
		void Build(const std::vector<ListedLight>& lights);

		std::vector<uint32_t> m_Data = std::vector<uint32_t>(8, 0u);
		std::vector<ListedLight> m_Listed;        // as they are in the lists: with their room
		std::vector<uint8_t> m_Moves;             // the ones that have been seen moving
		uint32_t m_Version = 1;
	};

}
