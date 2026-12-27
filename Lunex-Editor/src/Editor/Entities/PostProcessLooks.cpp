#include "stpch.h"
#include "PostProcessLooks.h"

namespace Lunex::PostProcessLooks {

	const std::vector<Look>& All() {
		const auto n = [](float v) { return glm::vec3(v); };
		static const std::vector<Look> all = {
			{ "Cave", "Darker, colder and with the corners closed", {
				{ "Exposure", n(0.7f) }, { "WhiteTemperature", n(5600.0f) }, { "Contrast", n(1.12f) }, { "Saturation", n(0.85f) },
				{ "EnableVignette", n(1.0f) }, { "VignetteIntensity", n(0.55f) }, { "VignetteSmoothness", n(0.7f) } } },
			{ "Golden Hour", "Warm light and soft shine", {
				{ "WhiteTemperature", n(8600.0f) }, { "HighlightColor", { 1.0f, 0.88f, 0.70f } }, { "ShadowColor", { 0.90f, 0.90f, 1.0f } },
				{ "Saturation", n(1.1f) }, { "EnableBloom", n(1.0f) }, { "BloomIntensity", n(0.7f) } } },
			{ "Cold Night", "Blue shadows and little colour", {
				{ "WhiteTemperature", n(4600.0f) }, { "ShadowColor", { 0.72f, 0.84f, 1.0f } }, { "Saturation", n(0.7f) }, { "Exposure", n(0.8f) } } },
			{ "Dream", "Bright, soft and pale", {
				{ "Saturation", n(0.7f) }, { "Contrast", n(0.82f) }, { "Exposure", n(1.25f) }, { "EnableBloom", n(1.0f) }, { "BloomIntensity", n(1.4f) },
				{ "BloomRadius", n(1.8f) }, { "HighlightColor", { 1.0f, 0.93f, 0.97f } } } },
			{ "Old Film", "Black and white with contrast", {
				{ "Saturation", n(0.0f) }, { "Contrast", n(1.25f) }, { "EnableVignette", n(1.0f) }, { "VignetteIntensity", n(0.6f) }, { "VignetteSmoothness", n(0.8f) } } },
			{ "Toxic", "Green air that makes one dizzy", {
				{ "WhiteTint", n(-0.8f) }, { "ShadowColor", { 0.80f, 1.0f, 0.70f } }, { "Contrast", n(1.15f) },
				{ "EnableChromaticAberration", n(1.0f) }, { "ChromaticAberrationIntensity", n(8.0f) } } },
		};
		return all;
	}

}
