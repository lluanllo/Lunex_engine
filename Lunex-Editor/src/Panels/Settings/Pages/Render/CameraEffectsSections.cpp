#include "stpch.h"
#include "RenderSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

namespace Lunex::RenderSections {

	namespace {
		bool SamplesSlider(const char* label, int& value, int min, int max, const char* tooltip) {
			float f = static_cast<float>(value);
			if (!UI::PropertySlider(label, f, static_cast<float>(min), static_cast<float>(max), "%.0f", tooltip)) return false;
			value = static_cast<int>(f);
			return true;
		}
	}

	void DrawCameraEffects() {
		using namespace UI;
		PostProcessConfig& pp = PostProcessRenderer::GetConfig();

		if (Settings::BeginSection("Motion Blur", false)) {
			PropertyCheckbox("Enable Motion Blur", pp.EnableMotionBlur, "Smears what moves on the screen (camera and meshes) while the shutter is open. Vulkan");
			if (pp.EnableMotionBlur) {
				PropertySlider("Shutter##MotionBlur", pp.MotionBlurShutter, 0.0f, 1.0f, "%.2f", "Fraction of the frame the shutter stays open (0.5 = 180 degrees)");
				SamplesSlider("Samples##MotionBlur", pp.MotionBlurSamples, 4, 32, "Samples along the motion (quality vs. performance)");
			}
			Settings::EndSection();
		}
		if (Settings::BeginSection("God Rays", false)) {
			PropertyCheckbox("Enable God Rays", pp.EnableGodRays, "Shafts of sunlight through the sky between objects (the sun light, else the first directional light). Vulkan");
			if (pp.EnableGodRays) {
				PropertySlider("Intensity##GodRays", pp.GodRaysIntensity, 0.0f, 4.0f, "%.2f", "Strength of the shafts");
				PropertySlider("Length##GodRays", pp.GodRaysLength, 0.05f, 1.0f, "%.2f", "How far towards the sun each shaft reaches");
				PropertySlider("Decay##GodRays", pp.GodRaysDecay, 0.8f, 1.0f, "%.3f", "Fading along the shaft");
				SamplesSlider("Samples##GodRays", pp.GodRaysSamples, 8, 128, "Samples per shaft (quality vs. performance)");
			}
			Settings::EndSection();
		}
	}

}
