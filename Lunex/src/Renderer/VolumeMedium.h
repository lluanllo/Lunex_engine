#pragma once

/**
 * @file VolumeMedium.h
 * @brief The medium that fills the air of the scene (fog, haze, smoke): what the World's Volume
 * evaluates to. The World sets it (World::Apply) and both renderers read it, as they read the
 * sky from SkyboxRenderer, so the renderers never depend on the scene.
 */

#include <glm/glm.hpp>

namespace Lunex {

	struct VolumeMedium {
		bool Enabled = false;
		glm::vec3 Scattering{ 0.0f };   // per unit length (color x density)
		glm::vec3 Absorption{ 0.0f };   // per unit length (absorption x density)
		glm::vec3 Emission{ 0.0f };     // radiance per unit length
		float Anisotropy = 0.0f;        // Henyey-Greenstein g: > 0 forward (shafts toward the sun)
		float Height = 0.0f;            // full density below it
		float Falloff = 0.0f;           // e-folds per unit above Height (0 = the same everywhere)
		float Distance = 300.0f;        // how far it goes from the camera (the sky is this far)
	};

	// The medium the renderers draw now
	class WorldVolume {
	public:
		static void Set(const VolumeMedium& medium) { Current() = medium; }
		static const VolumeMedium& Get() { return Current(); }

	private:
		static VolumeMedium& Current() { static VolumeMedium medium; return medium; }
	};

}
