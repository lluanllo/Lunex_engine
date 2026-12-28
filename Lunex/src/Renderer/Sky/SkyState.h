#pragma once

/**
 * @file SkyState.h
 * @brief What the renderers draw of the sky besides its baked light: the sun, the moon and the stars, sharp, the
 * light the sun of the scene gives, and the layer of clouds.
 *
 * World sets both from its graph (the renderers never include Scene), as it does with WorldSky and WorldVolume.
 */

#include "Renderer/Sky/CloudWeather.h"
#include "Renderer/Sky/DaySky.h"

#include <memory>

namespace Lunex {

	struct DaySkyFrame {
		bool Active = false;
		bool LightsScene = true;      // the sun light of the scene is this sky's: where it is, its color and strength
		bool FollowsLight = false;    // the other way round: the sun is where that light points from
		DaySkySettings Settings;
		DaySkyState State;
	};

	class WorldDaySky {
	public:
		static void Set(const DaySkyFrame& frame) { Current() = frame; }
		static const DaySkyFrame& Get() { return Current(); }

		// The sun light of the scene as it is drawn. `direction`: the way the light goes
		static void ApplyToSun(glm::vec3& direction, glm::vec3& color, float& intensity, bool preview = false) {
			const DaySkyFrame& f = Current();
			if (!f.Active) return;
			if (f.FollowsLight) {
				// (the picture of an asset has the sun of the scene: it does not move it)
				if (!preview) SceneSun() = -direction;
				else if (glm::length(SceneSun()) > 0.5f) direction = -SceneSun();
				if (!f.LightsScene) return;
				const glm::vec3 left = DaySky::Transmittance(-direction, f.Settings.Air) * glm::smoothstep(-0.015f, 0.01f, -direction.y);
				const float most = glm::max(left.r, glm::max(left.g, left.b));
				if (most > 1e-6f) color *= left / most;
				intensity *= most;
				return;
			}
			if (!f.LightsScene) return;
			direction = -f.State.LightFrom;
			color = f.State.LightColor;
			intensity = f.State.LightIntensity;
		}
		// Toward the sun by the light of the scene (FollowsLight)
		static glm::vec3& SceneSun() { static glm::vec3 sun{ 0.0f, 1.0f, 0.0f }; return sun; }

	private:
		static DaySkyFrame& Current() { static DaySkyFrame frame; return frame; }
	};

	// Sizes in kilometers, heights in meters over Ground
	struct CloudParams {
		float Coverage = 0.45f;       // 0 clear, 1 overcast
		float Type = 0.6f;            // 0 stratus, 0.5 stratocumulus, 1 cumulus
		float Density = 1.0f;
		float Altitude = 1500.0f, Thickness = 2500.0f;
		float ShapeScale = 6.0f, WeatherScale = 40.0f;
		float Detail = 0.35f;
		float Cirrus = 0.3f;
		glm::vec3 Color{ 1.0f };
		float Absorption = 0.35f;     // light lost inside: 0 none (snow white), 1 dark hearts and bases
		glm::vec3 AbsorptionColor{ 0.62f, 0.7f, 0.82f };   // of the light that is left
		float Variation = 0.4f;       // how much tone and thickness change from one cloud to another
		glm::vec2 Wind{ 12.0f, 4.0f };   // meters per second on X and Z
		float Shadow = 0.8f;
		float Haze = 60.0f;              // where most of a cloud has faded into the sky
		float Ground = 0.0f;
		float Lightning = 0.0f;          // strikes per minute (Sky/Lightning)
		float LightningPower = 1.0f, Thunder = 1.0f;
		int Seed = 0;
		float MapSize = 20.0f;           // side of the painted map (WorldClouds::State::Map), kilometers
		glm::vec2 MapCenter{ 0.0f };     // meters, X and Z
	};

	class WorldClouds {
	public:
		struct State {
			bool Enabled = false;
			CloudParams Params;
			glm::vec2 Drift{ 0.0f };     // how far the wind took them
			std::shared_ptr<const CloudMap> Map;   // painted by hand; null: none
		};
		static State& Get() { static State state; return state; }
	};

}
