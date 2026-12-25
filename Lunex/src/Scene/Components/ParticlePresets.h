#pragma once

/**
 * @file ParticlePresets.h
 * @brief Effects a particle system can start from. They fill in the settings only: everything can be changed after.
 */

#include "Scene/Components/ParticleComponents.h"

#include <span>

namespace Lunex::ParticlePresets {

	struct Preset {
		const char* Name;
		const char* Help;
		void (*Apply)(ParticleSystemComponent&);
	};

	std::span<const Preset> All();
	// `preset` over the default settings, started again. What is playing now is emptied
	void Apply(ParticleSystemComponent& ps, const Preset& preset);

}
