#pragma once

/**
 * @file GasPresets.h
 * @brief Fires, smokes and explosions a scene can start from: a gas domain, the sources that feed it and the particles that go with them. They fill in
 * the settings only: everything can be changed after.
 */

#include "Scene/Components/GasComponents.h"
#include "Scene/Components/ParticleComponents.h"

#include <optional>
#include <span>
#include <vector>

namespace Lunex::GasPresets {

	struct Source {
		const char* Name;
		glm::vec3 Position;                  // meters, from the middle of the floor of the domain
		glm::vec3 Size;                      // meters
		GasSourceComponent Settings;
	};
	// Particles that go with the gas: carried by it, or feeding it along their way
	struct Emitter {
		const char* Name;
		glm::vec3 Position;
		ParticleSystemComponent Particles;
		std::optional<GasSourceComponent> Feeds;
	};
	struct Setup {
		glm::vec3 Size{ 2.0f };              // of the domain, meters
		GasDomainComponent Domain;
		std::vector<Source> Sources;
		std::vector<Emitter> Emitters;
	};
	struct Preset {
		const char* Name;
		const char* Help;
		void (*Fill)(Setup&);
	};

	std::span<const Preset> All();

}
