#pragma once

/**
 * @file GameWorld.h
 * @brief The world (fog, sky, hour of the day, clouds) as a running game changes it: C++ scripts ("Lunex.World") and
 * blueprints both go through here.
 *
 * A game moves what the renderers draw (WorldVolume, SkyboxRenderer), never the World graph of
 * the scene: when the game stops (PlayChanges::Undo) the graph is applied again.
 */

#include "Renderer/Sky/SkyState.h"
#include "Renderer/VolumeMedium.h"

#include <glm/glm.hpp>

namespace Lunex::GameWorld {

	struct Fog {
		bool Enabled = false;
		FogParams Params;
	};

	// The fog the game set last, or the scene's World Volume before any change
	Fog GetFog();
	void SetFog(const Fog& fog);

	float GetSkyStrength();
	void SetSkyStrength(float strength);
	float GetSkyRotation();                       // degrees
	void SetSkyRotation(float degrees);
	glm::vec3 GetSkyColor();
	void SetSkyColor(const glm::vec3& color);     // the sky without an HDRI

	// The hour of a Day Night Sky (0 to 24) and the minutes a day lasts (0: it stands still)
	float GetTimeOfDay();
	void SetTimeOfDay(float hour);
	float GetDayLength();
	void SetDayLength(float minutes);
	glm::vec3 GetSunDirection();                  // toward the sun; below the horizon at night

	WorldClouds::State GetClouds();
	void SetClouds(bool enabled, const CloudParams& clouds);
	// A lightning that ends there, now (on this machine only)
	void StrikeLightning(const glm::vec3& foot, float power);

	// The game stopped: the scene's World graph is applied again if the game changed anything
	void Undo();

}
