#include "stpch.h"
#include "GameWorld.h"

#include "Renderer/Sky/Lightning.h"
#include "Renderer/SkyboxRenderer.h"
#include "Scene/World/World.h"

#include <algorithm>
#include <optional>

namespace Lunex::GameWorld {

	namespace {
		struct PlayState {
			std::optional<Fog> Current;   // from the scene's World Volume the first time it is read
			bool Touched = false;
		};
		PlayState& State() { static PlayState state; return state; }

		Fog& Current() {
			PlayState& s = State();
			if (!s.Current) {
				Fog fog;
				fog.Params = World::Get().EvaluateFog().value_or(FogParams{});
				fog.Enabled = WorldVolume::Get().Enabled;
				s.Current = fog;
			}
			return *s.Current;
		}
	}

	Fog GetFog() { return Current(); }

	void SetFog(const Fog& fog) {
		Current() = fog;
		State().Touched = true;
		VolumeMedium medium = VolumeMedium::FromFog(fog.Params);
		medium.Enabled = medium.Enabled && fog.Enabled;
		WorldVolume::Set(medium);
	}

	float GetSkyStrength() { return SkyboxRenderer::GetIntensity(); }
	void SetSkyStrength(float strength) { SkyboxRenderer::SetIntensity(std::max(strength, 0.0f)); State().Touched = true; }
	float GetSkyRotation() { return SkyboxRenderer::GetRotation(); }
	void SetSkyRotation(float degrees) { SkyboxRenderer::SetRotation(degrees); State().Touched = true; }
	glm::vec3 GetSkyColor() { return SkyboxRenderer::GetBackgroundColor(); }
	void SetSkyColor(const glm::vec3& color) {
		SkyboxRenderer::SetBackgroundColor(color);
		SkyboxRenderer::ApplyBackgroundClearColor();
		State().Touched = true;
	}

	float GetTimeOfDay() { return World::Get().GetTimeOfDay(); }
	void SetTimeOfDay(float hour) { World::Get().SetTimeOfDay(hour); }
	float GetDayLength() { return World::Get().GetDayLength(); }
	void SetDayLength(float minutes) { World::Get().SetDayLength(minutes); }
	glm::vec3 GetSunDirection() { return WorldDaySky::Get().State.Sun; }

	WorldClouds::State GetClouds() { return WorldClouds::Get(); }
	void SetClouds(bool enabled, const CloudParams& clouds) {
		WorldClouds::Get().Enabled = enabled;
		WorldClouds::Get().Params = clouds;
		State().Touched = true;
	}

	void StrikeLightning(const glm::vec3& foot, float power) { WorldLightning::Strike(foot, power); }

	void Undo() {
		World::Get().ResetTime();
		if (State().Touched) World::Get().Apply();
		State() = PlayState{};
	}

}
