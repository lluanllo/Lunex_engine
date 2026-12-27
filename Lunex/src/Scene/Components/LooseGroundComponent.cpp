#include "stpch.h"
#include "LooseGroundComponent.h"

#include <cmath>
#include <limits>

namespace Lunex {

	LooseGroundComponent& LooseGroundComponent::operator=(const LooseGroundComponent& o) {
#define LNX_COPY(f) f = o.f;
		LNX_LOOSE_GROUND_FIELDS(LNX_COPY)
#undef LNX_COPY
		Kind = o.Kind;
		Runtime.reset();
		return *this;
	}

	namespace {
		struct Preset {
			const char* Name;
			float Repose, PackedRepose, Packs, Strength, ToSides, Flow, Friction, Slows;
			glm::vec3 Color, PackedColor;
			float Roughness, Glow, Sparkle, Grain, Dust;
			const char* Surface;
			float Lumps, LumpSize, LumpsStay;
			float WindFrom, Drifts;
		};
		constexpr Preset kPresets[] = {
			{ "Fresh Snow", 45.0f, 65.0f, 0.65f, 3000.0f, 0.08f, 0.5f, 0.35f, 0.6f, { 0.86f, 0.89f, 0.94f }, { 0.62f, 0.70f, 0.82f }, 0.7f, 0.35f, 0.5f, 0.012f, 1.0f, "Snow", 0.6f, 0.032f, 0.85f, 5.0f, 1.0f },
			{ "Old Snow", 40.0f, 60.0f, 0.4f, 25000.0f, 0.15f, 0.4f, 0.25f, 0.4f, { 0.74f, 0.78f, 0.84f }, { 0.50f, 0.58f, 0.70f }, 0.5f, 0.3f, 0.35f, 0.03f, 0.5f, "Snow", 0.6f, 0.05f, 0.95f, 14.0f, 0.4f },
			{ "Dry Sand", 34.0f, 36.0f, 0.12f, 9000.0f, 0.75f, 0.8f, 0.6f, 0.35f, { 0.62f, 0.45f, 0.27f }, { 0.52f, 0.37f, 0.22f }, 0.9f, 0.0f, 0.12f, 0.006f, 0.8f, "Sand", 0.3f, 0.007f, 0.1f, 6.0f, 1.0f },
			{ "Wet Sand", 48.0f, 70.0f, 0.25f, 25000.0f, 0.4f, 0.4f, 0.65f, 0.25f, { 0.30f, 0.21f, 0.12f }, { 0.22f, 0.15f, 0.085f }, 0.6f, 0.0f, 0.05f, 0.006f, 0.15f, "Sand", 0.4f, 0.022f, 0.7f, 18.0f, 0.3f },
			{ "Ash", 38.0f, 50.0f, 0.75f, 1500.0f, 0.15f, 0.6f, 0.5f, 0.3f, { 0.20f, 0.19f, 0.185f }, { 0.09f, 0.087f, 0.085f }, 0.95f, 0.0f, 0.0f, 0.01f, 1.8f, "Dirt", 0.2f, 0.01f, 0.3f, 3.5f, 1.4f },
			{ "Mud", 14.0f, 22.0f, 0.1f, 9000.0f, 0.85f, 0.12f, 0.4f, 0.9f, { 0.105f, 0.066f, 0.038f }, { 0.07f, 0.043f, 0.025f }, 0.32f, 0.0f, 0.0f, 0.025f, 0.0f, "Mud", 0.25f, 0.03f, 0.6f, 100.0f, 0.0f },
			{ "Gravel", 40.0f, 42.0f, 0.06f, 60000.0f, 0.8f, 0.8f, 0.7f, 0.15f, { 0.27f, 0.26f, 0.245f }, { 0.23f, 0.22f, 0.21f }, 0.85f, 0.0f, 0.0f, 0.05f, 0.25f, "Gravel", 0.6f, 0.03f, 1.0f, 35.0f, 0.2f },
		};
		static_assert(std::size(kPresets) == static_cast<size_t>(LooseGroundPreset::Count));
	}

	const char* LooseGroundPresetName(LooseGroundPreset preset) { return kPresets[static_cast<int>(preset)].Name; }

	LooseGroundPreset LooseGroundPresetLike(const LooseGroundComponent& c) {
		size_t best = 0;
		float least = std::numeric_limits<float>::max();
		for (size_t i = 0; i < std::size(kPresets); i++) {
			const Preset& p = kPresets[i];
			const float apart = std::abs(c.Packs - p.Packs) + std::abs(c.ToSides - p.ToSides) + 0.5f * std::abs(std::log(std::max(c.Strength, 1.0f) / p.Strength)) + 2.0f * glm::distance(c.Color, p.Color) + (c.Surface == p.Surface ? 0.0f : 0.5f);
			if (apart < least) { least = apart; best = i; }
		}
		return static_cast<LooseGroundPreset>(best);
	}

	void ApplyLooseGroundPreset(LooseGroundComponent& c, LooseGroundPreset preset) {
		const Preset& p = kPresets[static_cast<int>(preset)];
		c.Repose = p.Repose;
		c.PackedRepose = p.PackedRepose;
		c.Packs = p.Packs;
		c.Strength = p.Strength;
		c.ToSides = p.ToSides;
		c.Flow = p.Flow;
		c.Friction = p.Friction;
		c.Slows = p.Slows;
		c.Color = p.Color;
		c.PackedColor = p.PackedColor;
		c.Roughness = p.Roughness;
		c.Glow = p.Glow;
		c.Sparkle = p.Sparkle;
		c.Grain = p.Grain;
		c.Dust = p.Dust;
		c.Surface = p.Surface;
		c.Lumps = p.Lumps;
		c.LumpSize = p.LumpSize;
		c.LumpsStay = p.LumpsStay;
		c.WindFrom = p.WindFrom;
		c.Drifts = p.Drifts;
	}

}
