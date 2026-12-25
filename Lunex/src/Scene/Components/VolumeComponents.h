#pragma once

/**
 * @file VolumeComponents.h
 * @brief Local participating media: smoke, clouds, mist or fire glow inside a box or a sphere
 * (the entity's transform places and stretches it). Both renderers draw it: the raster marches it
 * with the World Volume, the path tracer scatters light inside it. Particle systems in Volume mode
 * make the same kind of medium out of their particles.
 */

#include <glm/glm.hpp>

namespace Lunex {

	struct VolumeComponent {
		enum class VolumeShape { Box = 0, Sphere };

		VolumeShape Shape = VolumeShape::Box;
		float Density = 1.0f;                        // extinction per unit of length where the medium is full
		glm::vec3 Color{ 0.85f };                    // share of the light it scatters (the rest is absorbed)
		float Anisotropy = 0.2f;                     // > 0: light keeps going forward (bright toward the sun)
		glm::vec3 EmissionColor{ 1.0f, 0.45f, 0.15f };
		float EmissionStrength = 0.0f;               // light it gives off per unit of density
		float EdgeSoftness = 0.3f;                   // share of the shape over which it fades at its edge
		float NoiseScale = 0.5f;                     // noise features per unit of the world (0 = no noise)
		float NoiseStrength = 0.7f;                  // 0: uniform, 1: only where the noise is
		glm::vec3 NoiseVelocity{ 0.0f, 0.2f, 0.0f }; // drift of the noise (units per second, while playing)
		int Seed = 0;

		// ---- Runtime (not serialized) ----
		glm::vec3 NoiseOffset{ 0.0f };               // how far the noise drifted
	};

	// Serialized fields of VolumeComponent (the shape is an enum, handled separately)
#define LNX_VOLUME_FIELDS(F) F(Density) F(Color) F(Anisotropy) F(EmissionColor) F(EmissionStrength) F(EdgeSoftness) \
	F(NoiseScale) F(NoiseStrength) F(NoiseVelocity) F(Seed)

}
