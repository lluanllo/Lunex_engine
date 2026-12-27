#pragma once

/**
 * @file PostProcessZones.h
 * @brief The image settings of a place over those of the project: which ones a zone can change, how far it reaches and
 * how they mix on the way in. Nothing here knows about the scene (Post Process Zone components: SceneLook.h).
 */

#include <glm/glm.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace Lunex {

	struct PostProcessConfig;

	// A setting of PostProcessConfig that a zone can have of its own
	struct PostProcessField {
		enum class Type { Number, Whole, Switch, Color, ToneMapper };

		const char* Name;                 // of the field: "BloomIntensity"
		const char* Group;                // "Bloom"
		const char* Label;                // "Bloom Intensity"
		const char* Help;
		Type Kind = Type::Number;
		float Min = 0.0f, Max = 1.0f;
		const char* Format = "%.2f";
		const char* Strength = nullptr;   // of a Switch: the setting that makes its effect come and go little by little
		glm::vec3 (*Read)(const PostProcessConfig&) = nullptr;             // x alone but for a Color
		void (*Write)(PostProcessConfig&, const glm::vec3&) = nullptr;
	};

	struct PostProcessOverride {
		std::string Name;                 // of a PostProcessField
		glm::vec3 Value{ 0.0f };
	};

	namespace PostProcessZones {

		enum class Area { Everywhere = 0, Box, Sphere };

		const std::vector<PostProcessField>& Fields();
		const PostProcessField* Find(std::string_view name);

		// The settings `config` with those of a zone over them: `weight` 0 leaves them as they are, 1 takes the zone's.
		// An effect that only one of the two has comes in from nothing
		void Mix(PostProcessConfig& config, const std::vector<PostProcessOverride>& values, float weight);

		// How much of a zone there is at `eye`: 1 inside, down to 0 at `fade` metres of its edge.
		// `world`: the unit box or ball of the zone (its size is the scale)
		float Reach(Area area, const glm::mat4& world, float fade, const glm::vec3& eye);

	}

}
