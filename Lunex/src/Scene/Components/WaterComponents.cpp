#include "stpch.h"
#include "WaterComponents.h"

namespace Lunex {

	WaterComponent& WaterComponent::operator=(const WaterComponent& o) {
#define LNX_COPY(f) f = o.f;
		LNX_WATER_FIELDS(LNX_COPY)
#undef LNX_COPY
		Kind = o.Kind;
		Runtime.reset();
		return *this;
	}

	namespace {
		struct Preset { const char* Name; glm::vec3 Color; float Clarity; glm::vec3 FoamColor; float Foam, FoamLife, Ripples, RippleSize, Roughness, Density, Drag; };
		constexpr Preset kPresets[] = {
			{ "Clear", { 0.01f, 0.10f, 0.12f }, 8.0f, { 0.92f, 0.96f, 0.98f }, 0.8f, 2.0f, 0.25f, 0.6f, 0.03f, 1000.0f, 1.0f },
			{ "Pond", { 0.025f, 0.07f, 0.03f }, 1.2f, { 0.75f, 0.8f, 0.7f }, 0.5f, 3.0f, 0.15f, 0.5f, 0.05f, 1000.0f, 1.0f },
			{ "River", { 0.02f, 0.12f, 0.13f }, 3.0f, { 0.9f, 0.95f, 0.97f }, 1.0f, 3.0f, 0.35f, 0.7f, 0.05f, 1000.0f, 1.0f },
			{ "Sea", { 0.005f, 0.05f, 0.09f }, 5.0f, { 0.95f, 0.98f, 1.0f }, 1.2f, 5.0f, 0.5f, 1.5f, 0.06f, 1025.0f, 1.0f },
			{ "Mud", { 0.10f, 0.06f, 0.03f }, 0.15f, { 0.3f, 0.22f, 0.14f }, 0.4f, 6.0f, 0.08f, 0.8f, 0.35f, 1600.0f, 6.0f },
		};
		static_assert(std::size(kPresets) == static_cast<size_t>(WaterPreset::Count));
	}

	const char* WaterPresetName(WaterPreset preset) { return kPresets[static_cast<int>(preset)].Name; }

	void ApplyWaterPreset(WaterComponent& c, WaterPreset preset) {
		const Preset& p = kPresets[static_cast<int>(preset)];
		c.Color = p.Color;
		c.Clarity = p.Clarity;
		c.FoamColor = p.FoamColor;
		c.Foam = p.Foam;
		c.FoamLife = p.FoamLife;
		c.Ripples = p.Ripples;
		c.RippleSize = p.RippleSize;
		c.Roughness = p.Roughness;
		c.Density = p.Density;
		c.Drag = p.Drag;
	}

}
