#include "stpch.h"
#include "SoftBodyComponents.h"

namespace Lunex {

	SoftBodyComponent& SoftBodyComponent::operator=(const SoftBodyComponent& o) {
#define LNX_COPY(f) f = o.f;
		LNX_SOFT_BODY_FIELDS(LNX_COPY)
#undef LNX_COPY
		Attached = o.Attached;
		Inspected = false;
		Runtime.reset();
		return *this;
	}

	bool IsAttached(const SoftBodyComponent& component, const glm::vec3& point, const glm::vec3& scale, float low, float high, float cell) {
		switch (component.Attached) {
			case SoftBodyComponent::Hold::Nothing: return false;
			case SoftBodyComponent::Hold::Bottom: return point.y < low + cell * 0.5f;
			case SoftBodyComponent::Hold::Top: return point.y > high - cell * 0.5f;
			case SoftBodyComponent::Hold::Around: return glm::distance(point, component.AttachPoint * scale) <= component.AttachRadius;
		}
		return false;
	}

	namespace {
		struct Preset { const char* Name; float Stiffness, KeepsVolume, Damping, Dents, Density, Friction; };
		constexpr Preset kPresets[] = {
			{ "Jelly", 8.0f, 0.95f, 0.8f, 0.0f, 400.0f, 0.5f },
			{ "Cushion", 12.0f, 0.3f, 8.0f, 0.0f, 60.0f, 0.9f },
			{ "Rubber", 300.0f, 0.95f, 1.0f, 0.0f, 900.0f, 1.2f },
			{ "Balloon", 6.0f, 0.9f, 2.0f, 0.0f, 8.0f, 0.7f },
			{ "Flesh", 25.0f, 0.95f, 5.0f, 0.0f, 1000.0f, 0.7f },
			{ "Clay", 60.0f, 0.9f, 10.0f, 0.05f, 1400.0f, 1.0f },
		};
		static_assert(std::size(kPresets) == static_cast<size_t>(SoftBodyPreset::Count));
	}

	const char* SoftBodyPresetName(SoftBodyPreset preset) { return kPresets[static_cast<int>(preset)].Name; }

	void ApplySoftBodyPreset(SoftBodyComponent& component, SoftBodyPreset preset) {
		const Preset& p = kPresets[static_cast<int>(preset)];
		component.Stiffness = p.Stiffness;
		component.KeepsVolume = p.KeepsVolume;
		component.Damping = p.Damping;
		component.Dents = p.Dents;
		component.Density = p.Density;
		component.Friction = p.Friction;
	}

}
