#pragma once

/**
 * @file Quality.h
 * @brief How much of what a scene asks for is drawn: factors laid over the author's values
 * (shadow resolution, fog slices, rays...), so the same scene runs on a small card without editing it.
 *
 * The values of a scene or a project say how it looks and stay as they are: 1 draws them, less is
 * cheaper, more is finer. No effect is turned on or off here. A level fills every factor.
 * Section "Quality" of the project settings: scripts and build profiles set "Quality.Level" to
 * "Low", "Medium", "High" or "Ultra", or a factor by its name.
 */

#include "Renderer/Shadows/ShadowTypes.h"

#include <string>

namespace Lunex {

	struct QualityConfig {
		float ShadowResolution = 1.0f;   // of the shadow maps: sun, spots and points
		float ShadowDistance = 1.0f;     // how far the sun's shadows reach
		float VolumeSteps = 1.0f;        // slices of the grid the fog is computed in (raster)
		float LightProbes = 1.0f;        // rays and updates of the traced light probes (raster)
		float EffectSamples = 1.0f;      // reflections, bounced light, motion blur and light shafts in screen space
		float TracedResolution = 1.0f;   // of the path traced image (at most its full size)
		float RasterResolution = 1.0f;   // of the rasterized image, when it is upscaled (DLSS, Lunex Upscaler)
		float Detail = 1.0f;             // of the meshes far away: 1 swaps them when the difference is under a pixel, more is finer, 0 always draws them whole (raster, Vulkan)

		float GasResolution = 1.0f;      // voxels of the fires, smokes and explosions, along a side (raster, Vulkan)

		bool operator==(const QualityConfig&) const = default;
	};

	#define LNX_QUALITY_FIELDS(X) \
		X(ShadowResolution) X(ShadowDistance) X(VolumeSteps) X(LightProbes) X(EffectSamples) X(TracedResolution) X(RasterResolution) X(Detail) X(GasResolution)

	namespace Quality {

		QualityConfig& Get();

		inline constexpr int kLevels = 4;
		inline constexpr const char* kLevelNames[kLevels] = { "Low", "Medium", "High", "Ultra" };
		inline constexpr const char* kCustom = "Custom";
		QualityConfig Level(int level);
		// The level the factors are those of, else kCustom
		const char* LevelName(const QualityConfig& config);
		// Any case; false (and nothing changes) when there is no such level
		bool SetLevel(QualityConfig& config, const std::string& name);

		// A factor by name, or QualityLevel from 0 (Low) to 3 (Ultra) (benchmark scripts); false when there is none
		bool SetField(QualityConfig& config, const std::string& name, float value);

		// A count of samples, rays or steps by a factor, at least 1
		int Scaled(int count, float factor);
		// The upscaling mode (0 full resolution, Quality, Balanced, Performance, 4 Ultra Performance) an image is rebuilt
		// from: the one that was chosen, or a smaller one that still draws the part of it that the factor
		// (TracedResolution, RasterResolution) asks for
		int UpscaleMode(int chosen, float factor);
		// Width of a mode's image over the view's
		float UpscaleModeScale(int mode);
		// The shadows the author asked for as they are drawn
		ShadowConfig Shadows(const ShadowConfig& authored);

	}

}
