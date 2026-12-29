#pragma once

/**
 * @file ForceField.h
 * @brief Wind, pushes, magnets, whirlwinds, eddies and thick air: what a field does at a point. The same in here (bodies,
 * cloth, soft bodies, water, particles of the CPU) as in the shaders of the particles and the gas
 * (assets/shaders/vulkan/shared/force_field.glsl): change both. No scene and no graphics API: tested alone.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	struct ForceField {
		enum class Kind { Wind = 0, Push, Attract, Vortex, Turbulence, Thick };
		enum class Area { Everywhere = 0, Box, Sphere, Cone };
		// What it acts on
		enum : uint32_t { Bodies = 1, Cloth = 2, Soft = 4, Particles = 8, Gas = 16, Water = 32, Ground = 64, Plants = 128, All = 255 };
		static constexpr int kMaxOnGpu = 16;
		static constexpr float kFollow = 2.5f;   // 1/s: how fast a particle takes the speed of the air (and simulate.comp)

		// As force_field.glsl reads it (std430)
		struct Shape {
			glm::mat4 ToArea{ 1.0f };        // from the world to its unit shape (-0.5..0.5)
			glm::vec4 Axis{ 0.0f, 0.0f, -1.0f, 0.0f };   // where it blows to, or what it turns about; w kind
			glm::vec4 Middle{ 0.0f };        // w area
			glm::vec4 Power{ 0.0f };         // strength; pull and lift of a vortex; falloff 0..1
			glm::vec4 Gust{ 0.0f };          // share of the gusts, features per metre, seconds
		};
		static_assert(sizeof(Shape) == 128, "std430 layout of shared/force_field.glsl");

		Shape Data;
		uint32_t Acts = All;
		float Grip = 1.0f;                   // times what the air really pushes a body with
		bool StoppedByWalls = false;
		glm::vec3 Min{ -1e30f }, Max{ 1e30f };   // of its area
		// The way it comes from at a point (a unit vector), and how far it is to where it begins
		glm::vec3 From(const glm::vec3& at, float& distance) const;
	};

	// What the fields do at a point
	struct FieldEffect {
		glm::vec3 Air{ 0.0f };               // speed of the air, m/s
		float Blow = 0.0f;                   // 0..1, how much of the air there goes at that speed
		glm::vec3 Push{ 0.0f };              // m/s2, the same for what weighs little and what weighs a lot
		float Thick = 0.0f;                  // 1/s, share of the speed that is lost

		bool Any() const { return Blow > 0.0f || Thick > 0.0f || Push != glm::vec3(0.0f); }
		void Add(const FieldEffect& other, float share = 1.0f);
		// Something light goes with the air: `follow` is the share of the difference it takes per second
		glm::vec3 Move(const glm::vec3& velocity, float follow, float dt) const;
	};

	class ForceFields {
	public:
		std::vector<ForceField> Items;

		bool Empty() const { return Items.empty(); }
		// Only the ones that act on `what` and may reach a box
		ForceFields Near(uint32_t what, const glm::vec3& min, const glm::vec3& max) const;
		FieldEffect At(const glm::vec3& point) const;
		static FieldEffect Of(const ForceField& field, const glm::vec3& point);
	};

	// Impulse (N s) that the air gives to a face in `dt`: `normal` out of the thing, `velocity` of the face
	glm::vec3 AirOnFace(const FieldEffect& air, const glm::vec3& velocity, const glm::vec3& normal, float area, float dt);

}
