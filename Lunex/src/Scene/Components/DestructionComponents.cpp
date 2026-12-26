#include "stpch.h"
#include "DestructionComponents.h"

namespace Lunex {

	DestructibleComponent& DestructibleComponent::operator=(const DestructibleComponent& o) {
#define LNX_COPY(f) f = o.f;
		LNX_DESTRUCTIBLE_FIELDS(LNX_COPY)
#undef LNX_COPY
		Pattern = o.Pattern;
		HeldBy = o.HeldBy;
		Explode = 0.0f;
		Inspected = false;
		Runtime.reset();
		return *this;
	}

	namespace {
		using Pattern = Geo::FractureSettings::Pattern;
		struct Preset { const char* Name; Pattern Shape; int Pieces; float Strength, Carries, Density; };
		constexpr Preset kPresets[] = {
			{ "Concrete", Pattern::Even, 60, 150.0f, 400.0f, 2400.0f },
			{ "Brick", Pattern::Clustered, 90, 70.0f, 250.0f, 1800.0f },
			{ "Rock", Pattern::Even, 30, 350.0f, 1500.0f, 2700.0f },
			{ "Wood", Pattern::Splinters, 40, 90.0f, 900.0f, 600.0f },
			{ "Glass", Pattern::Clustered, 120, 6.0f, 60.0f, 2500.0f },
			{ "Ice", Pattern::Clustered, 60, 35.0f, 200.0f, 917.0f },
		};
		static_assert(std::size(kPresets) == static_cast<size_t>(DestructiblePreset::Count));
	}

	const char* DestructiblePresetName(DestructiblePreset preset) { return kPresets[static_cast<int>(preset)].Name; }

	void ApplyDestructiblePreset(DestructibleComponent& component, DestructiblePreset preset) {
		const Preset& p = kPresets[static_cast<int>(preset)];
		component.Pattern = p.Shape;
		component.Pieces = p.Pieces;
		component.Strength = p.Strength;
		component.Carries = p.Carries;
		component.Density = p.Density;
	}

}
