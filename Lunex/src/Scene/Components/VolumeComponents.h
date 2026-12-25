#pragma once

/**
 * @file VolumeComponents.h
 * @brief Local participating media: smoke, clouds, mist or fire glow inside a box or a sphere
 * (the entity's transform places and stretches it). Both renderers draw it: the raster marches it
 * with the World Volume, the path tracer scatters light inside it. Particle systems in Volume mode
 * make the same kind of medium out of their particles.
 * VolumetricCloudsComponent is the sky's own layer of clouds.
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

	// A layer of clouds over the whole scene, at the height of the entity. Only the Vulkan renderer draws
	// it, and only the first enabled one of the scene
	struct VolumetricCloudsComponent {
		bool Enabled = true;
		float Coverage = 0.5f;                       // 0 clear sky, 1 overcast
		float CloudType = 0.6f;                      // 0 flat layers (stratus), 0.5 broken lumps (stratocumulus), 1 tall heaps (cumulus)
		float Density = 1.0f;
		float Altitude = 1500.0f;                    // where they start, over the entity (meters)
		float Thickness = 2500.0f;
		float ShapeScale = 6.0f;                     // size of the heaps' pattern (km)
		float WeatherScale = 40.0f;                  // size of the pattern of clouded and clear areas (km)
		float Detail = 0.35f;                        // how much the edges fray
		float Cirrus = 0.3f;                         // thin ice clouds high above the layer
		glm::vec3 Color{ 1.0f };                     // of the light they scatter
		glm::vec2 Wind{ 12.0f, 4.0f };               // meters per second, X and Z
		float ShadowStrength = 0.8f;                 // of their shadow on the scene
		float Haze = 60.0f;                          // km at which most of a cloud fades into the sky
		int Seed = 0;

		// ---- Runtime (not serialized) ----
		glm::vec2 WindOffset{ 0.0f };                // how far the wind took them
	};

	// Serialized fields of VolumetricCloudsComponent
#define LNX_CLOUDS_FIELDS(F) F(Enabled) F(Coverage) F(CloudType) F(Density) F(Altitude) F(Thickness) F(ShapeScale) \
	F(WeatherScale) F(Detail) F(Cirrus) F(Color) F(Wind) F(ShadowStrength) F(Haze) F(Seed)

}
