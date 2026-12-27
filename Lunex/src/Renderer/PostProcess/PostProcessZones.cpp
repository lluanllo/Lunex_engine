#include "stpch.h"
#include "PostProcessZones.h"

#include "PostProcessRenderer.h"

#include <algorithm>
#include <cmath>

namespace Lunex::PostProcessZones {

	namespace {
		using Type = PostProcessField::Type;

		std::vector<PostProcessField> Build() {
			std::vector<PostProcessField> all;
			// A field of the settings: its reader and its writer
			#define LNX_ACCESS(name) \
				[](const PostProcessConfig& c) { return glm::vec3(static_cast<float>(c.name)); }, \
				[](PostProcessConfig& c, const glm::vec3& v) { using T = decltype(c.name); \
					if constexpr (std::is_same_v<T, bool>) c.name = v.x > 0.5f; else if constexpr (std::is_same_v<T, int>) c.name = static_cast<int>(std::lround(v.x)); else c.name = v.x; }
			#define LNX_NUMBER(name, group, label, min, max, format, help) all.push_back({ #name, group, label, help, Type::Number, min, max, format, nullptr, LNX_ACCESS(name) });
			#define LNX_WHOLE(name, group, label, min, max, help) all.push_back({ #name, group, label, help, Type::Whole, min, max, "%.0f", nullptr, LNX_ACCESS(name) });
			#define LNX_SWITCH(name, group, label, strength, help) all.push_back({ #name, group, label, help, Type::Switch, 0.0f, 1.0f, "%.0f", #strength, LNX_ACCESS(name) });
			#define LNX_COLOR(name, group, label, help) all.push_back({ #name, group, label, help, Type::Color, 0.0f, 1.0f, "%.2f", nullptr, \
				[](const PostProcessConfig& c) { return c.name; }, [](PostProcessConfig& c, const glm::vec3& v) { c.name = v; } });

			LNX_NUMBER(Exposure, "Exposure", "Exposure", 0.01f, 10.0f, "%.2f", "Times the light of the image")
			LNX_SWITCH(EnableEyeAdaptation, "Exposure", "Eye Adaptation", EyeAmount, "The exposure follows how bright the image is")
			LNX_NUMBER(EyeAmount, "Exposure", "Adaptation Amount", 0.0f, 1.0f, "%.2f", "How much of the difference the eye makes up for")
			LNX_NUMBER(EyeDarkStops, "Exposure", "Stops in the Dark", 0.0f, 8.0f, "%.1f", "The most the eye opens in a dark place")
			LNX_NUMBER(EyeBrightStops, "Exposure", "Stops in the Light", 0.0f, 8.0f, "%.1f", "The most the eye closes in a bright place")
			LNX_NUMBER(EyeSpeedToLight, "Exposure", "Speed to the Light", 0.1f, 10.0f, "%.1f", "How fast the dazzle goes away")
			LNX_NUMBER(EyeSpeedToDark, "Exposure", "Speed to the Dark", 0.1f, 10.0f, "%.1f", "How fast it starts to see in a dark place")

			LNX_NUMBER(WhiteTemperature, "Color", "Temperature", 1500.0f, 15000.0f, "%.0f K", "The light taken as white. Under 6500 the image turns blue, over it orange")
			LNX_NUMBER(WhiteTint, "Color", "Tint", -1.0f, 1.0f, "%.2f", "Green or magenta")
			LNX_NUMBER(Contrast, "Color", "Contrast", 0.0f, 2.0f, "%.2f", "Around the middle grey")
			LNX_NUMBER(Saturation, "Color", "Saturation", 0.0f, 2.0f, "%.2f", "0: black and white")
			LNX_COLOR(ShadowColor, "Color", "Shadows", "Tint of what is dark")
			LNX_NUMBER(ShadowLevel, "Color", "Shadows Level", 0.0f, 2.0f, "%.2f", "How bright what is dark is")
			LNX_COLOR(MidColor, "Color", "Midtones", "Tint of what is neither dark nor bright")
			LNX_NUMBER(MidLevel, "Color", "Midtones Level", 0.0f, 2.0f, "%.2f", "How bright the middle tones are")
			LNX_COLOR(HighlightColor, "Color", "Highlights", "Tint of what is bright")
			LNX_NUMBER(HighlightLevel, "Color", "Highlights Level", 0.0f, 2.0f, "%.2f", "How bright what is bright is")
			all.push_back({ "ToneMapOperator", "Color", "Tone Mapping", "How the light becomes colours of the screen. It changes at once, half way in", Type::ToneMapper, 0.0f, 3.0f, "%.0f", nullptr, LNX_ACCESS(ToneMapOperator) });
			LNX_NUMBER(Gamma, "Color", "Gamma", 1.0f, 3.0f, "%.2f", "2.2: a usual screen")

			LNX_SWITCH(EnableBloom, "Bloom", "Bloom", BloomIntensity, "What is bright shines around")
			LNX_NUMBER(BloomIntensity, "Bloom", "Bloom Intensity", 0.0f, 5.0f, "%.2f", "How much it shines")
			LNX_NUMBER(BloomThreshold, "Bloom", "Bloom Threshold", 0.0f, 10.0f, "%.2f", "How bright something has to be to shine")
			LNX_NUMBER(BloomRadius, "Bloom", "Bloom Radius", 0.1f, 5.0f, "%.2f", "How far it reaches")

			LNX_SWITCH(EnableVignette, "Lens", "Vignette", VignetteIntensity, "Dark corners")
			LNX_NUMBER(VignetteIntensity, "Lens", "Vignette Intensity", 0.0f, 2.0f, "%.2f", "How far the dark comes in")
			LNX_NUMBER(VignetteSmoothness, "Lens", "Vignette Smoothness", 0.01f, 1.0f, "%.2f", "How soft its edge is")
			LNX_NUMBER(VignetteRoundness, "Lens", "Vignette Roundness", 0.0f, 2.0f, "%.2f", "Its shape")
			LNX_SWITCH(EnableChromaticAberration, "Lens", "Chromatic Aberration", ChromaticAberrationIntensity, "Fringes of colour towards the edges")
			LNX_NUMBER(ChromaticAberrationIntensity, "Lens", "Aberration Intensity", 0.0f, 20.0f, "%.1f", "How wide the fringes are")
			LNX_SWITCH(EnableLensFlare, "Lens", "Lens Flare", LensFlareIntensity, "Ghosts of the bright lights")
			LNX_NUMBER(LensFlareIntensity, "Lens", "Flare Intensity", 0.0f, 3.0f, "%.2f", "How bright they are")
			LNX_SWITCH(EnableMotionBlur, "Lens", "Motion Blur", MotionBlurShutter, "Smears what moves")
			LNX_NUMBER(MotionBlurShutter, "Lens", "Shutter", 0.0f, 1.0f, "%.2f", "Fraction of the frame it stays open")

			LNX_SWITCH(EnableGodRays, "Light", "God Rays", GodRaysIntensity, "Shafts of the sun between the objects")
			LNX_NUMBER(GodRaysIntensity, "Light", "God Rays Intensity", 0.0f, 4.0f, "%.2f", "How bright they are")
			LNX_SWITCH(EnableAO, "Light", "Ambient Occlusion", AOIntensity, "Contact shadows of the ambient light")
			LNX_NUMBER(AOIntensity, "Light", "Occlusion Intensity", 0.0f, 4.0f, "%.2f", "How dark they are")
			LNX_NUMBER(AORadius, "Light", "Occlusion Radius", 0.05f, 5.0f, "%.2f", "Metres")

			#undef LNX_COLOR
			#undef LNX_SWITCH
			#undef LNX_WHOLE
			#undef LNX_NUMBER
			#undef LNX_ACCESS
			return all;
		}

		const PostProcessOverride* Of(const std::vector<PostProcessOverride>& values, std::string_view name) {
			for (const PostProcessOverride& v : values) if (v.Name == name) return &v;
			return nullptr;
		}
	}

	const std::vector<PostProcessField>& Fields() {
		static const std::vector<PostProcessField> all = Build();
		return all;
	}

	const PostProcessField* Find(std::string_view name) {
		for (const PostProcessField& f : Fields()) if (name == f.Name) return &f;
		return nullptr;
	}

	void Mix(PostProcessConfig& config, const std::vector<PostProcessOverride>& values, float weight) {
		weight = std::clamp(weight, 0.0f, 1.0f);
		if (weight <= 0.0f || values.empty()) return;
		const PostProcessConfig before = config;
		for (const PostProcessOverride& v : values) {
			const PostProcessField* f = Find(v.Name);
			if (!f || f->Kind == Type::Switch) continue;
			const glm::vec3 from = f->Read(before);
			if (f->Kind == Type::ToneMapper) { if (weight >= 0.5f) f->Write(config, v.Value); }
			// (light and kelvins are felt by how many times more they are)
			else if (from.x > 0.0f && v.Value.x > 0.0f && (v.Name == "Exposure" || v.Name == "WhiteTemperature"))
				f->Write(config, glm::vec3(from.x * std::pow(v.Value.x / from.x, weight)));
			else f->Write(config, glm::mix(from, v.Value, weight));
		}
		for (const PostProcessOverride& v : values) {
			const PostProcessField* f = Find(v.Name);
			if (!f || f->Kind != Type::Switch) continue;
			const bool was = f->Read(before).x > 0.5f, wanted = v.Value.x > 0.5f;
			if (was == wanted) continue;
			f->Write(config, glm::vec3(wanted || weight < 1.0f ? 1.0f : 0.0f));
			const PostProcessField* strength = f->Strength ? Find(f->Strength) : nullptr;
			if (!strength) continue;
			const PostProcessOverride* own = Of(values, strength->Name);
			const float there = wanted && own ? own->Value.x : strength->Read(before).x;
			strength->Write(config, glm::vec3(there * (wanted ? weight : 1.0f - weight)));
		}
	}

	float Reach(Area area, const glm::mat4& world, float fade, const glm::vec3& eye) {
		if (area == Area::Everywhere) return 1.0f;
		const glm::vec3 size(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
		if (std::min({ size.x, size.y, size.z }) < 1e-5f) return 0.0f;
		const glm::vec3 to = eye - glm::vec3(world[3]);
		const glm::vec3 at(glm::dot(to, glm::vec3(world[0])) / size.x, glm::dot(to, glm::vec3(world[1])) / size.y, glm::dot(to, glm::vec3(world[2])) / size.z);
		float out = 0.0f;   // metres out of it
		if (area == Area::Box) out = glm::length(glm::max(glm::abs(at) - size * 0.5f, glm::vec3(0.0f)));
		else {
			// (of a ball that is squashed, along the line to its middle)
			const float share = glm::length(at / (size * 0.5f));
			if (share > 1.0f) out = glm::length(at) * (1.0f - 1.0f / share);
		}
		if (out <= 0.0f) return 1.0f;
		return out < fade ? 1.0f - glm::smoothstep(0.0f, 1.0f, out / fade) : 0.0f;
	}

}
