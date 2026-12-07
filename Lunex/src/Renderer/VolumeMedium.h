#pragma once

/**
 * @file VolumeMedium.h
 * @brief The medium that fills the air of the scene (fog, haze, smoke): what the World's Volume
 * evaluates to. The World sets it (World::Apply) and both renderers read it, as they read the
 * sky from SkyboxRenderer, so the renderers never depend on the scene.
 */

#include <glm/glm.hpp>

#include <algorithm>

namespace Lunex {

	// The medium in the terms of the World Volume node (and of scripts)
	struct FogParams {
		glm::vec3 Color{ 0.85f, 0.88f, 0.92f };   // of the light it scatters
		float Density = 0.02f;
		float Anisotropy = 0.4f;
		glm::vec3 Absorption{ 0.0f };
		glm::vec3 Emission{ 1.0f };
		float EmissionStrength = 0.0f;
		float Height = 0.0f, Falloff = 0.15f, Distance = 300.0f;
	};

	struct VolumeMedium {
		bool Enabled = false;
		glm::vec3 Scattering{ 0.0f };   // per unit length (color x density)
		glm::vec3 Absorption{ 0.0f };   // per unit length (absorption x density)
		glm::vec3 Emission{ 0.0f };     // radiance per unit length
		float Anisotropy = 0.0f;        // Henyey-Greenstein g: > 0 forward (shafts toward the sun)
		float Height = 0.0f;            // full density below it
		float Falloff = 0.0f;           // e-folds per unit above Height (0 = the same everywhere)
		float Distance = 300.0f;        // how far it goes from the camera (the sky is this far)

		static VolumeMedium FromFog(const FogParams& fog) {
			VolumeMedium m;
			const float density = std::max(fog.Density, 0.0f);
			m.Scattering = glm::max(fog.Color, glm::vec3(0.0f)) * density;
			m.Absorption = glm::max(fog.Absorption, glm::vec3(0.0f)) * density;
			m.Emission = glm::max(fog.Emission, glm::vec3(0.0f)) * std::max(fog.EmissionStrength, 0.0f);
			m.Anisotropy = glm::clamp(fog.Anisotropy, -0.95f, 0.95f);
			m.Height = fog.Height;
			m.Falloff = std::max(fog.Falloff, 0.0f);
			m.Distance = std::max(fog.Distance, 1.0f);
			m.Enabled = density > 0.0f || glm::any(glm::greaterThan(m.Emission, glm::vec3(0.0f)));
			return m;
		}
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
