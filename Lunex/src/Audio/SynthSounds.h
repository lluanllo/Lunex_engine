#pragma once

/**
 * @file SynthSounds.h
 * @brief Sounds that the engine makes itself, without files: fire, blasts and water. They are used as if they were
 * audio files of the project called "Fire.synth", "Explosion.synth"... (AudioDecoder makes them the first time).
 */

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	struct AudioPcm;

	namespace SynthSounds {
		constexpr const char* kExtension = ".synth";
		// Fire, Stream and Rush go round without a seam; Explosion and Splash play once
		const std::vector<std::string>& Names();
		bool IsOne(const std::filesystem::path& path);   // by its name: there is no file
		// Mono, always the same for the same name. Null: there is no such sound
		std::shared_ptr<AudioPcm> Make(const std::string& name);
	}

}
