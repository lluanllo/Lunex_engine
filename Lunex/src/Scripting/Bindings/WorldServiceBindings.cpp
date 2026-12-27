#include "stpch.h"
#include "ScriptBindings.h"
#include "Scripting/Runtime/GameWorld.h"

// "Lunex.World": GameWorld (fog, sky, hour of the day and clouds as the game changes them)

namespace Lunex::ScriptBindings {

	namespace {
		void Copy3(const glm::vec3& v, float* out) { for (int i = 0; i < 3; i++) out[i] = v[i]; }
		glm::vec3 Vec3Of(const float* v) { return glm::vec3(v[0], v[1], v[2]); }
	}

	void BindWorldService() {
		static WorldService t{};
		t.Size = sizeof(WorldService);
		t.GetFog = [](FogValues* out) {
			if (!out) return;
			const GameWorld::Fog fog = GameWorld::GetFog();
			const FogParams& f = fog.Params;
			out->Enabled = fog.Enabled ? 1 : 0;
			Copy3(f.Color, out->Color);
			out->Density = f.Density;
			out->Anisotropy = f.Anisotropy;
			Copy3(f.Absorption, out->Absorption);
			Copy3(f.Emission, out->Emission);
			out->EmissionStrength = f.EmissionStrength;
			out->Height = f.Height;
			out->Falloff = f.Falloff;
			out->Distance = f.Distance;
		};
		t.SetFog = [](const FogValues* in) {
			if (!in) return;
			GameWorld::Fog fog;
			FogParams& f = fog.Params;
			f.Color = Vec3Of(in->Color);
			f.Density = in->Density;
			f.Anisotropy = in->Anisotropy;
			f.Absorption = Vec3Of(in->Absorption);
			f.Emission = Vec3Of(in->Emission);
			f.EmissionStrength = in->EmissionStrength;
			f.Height = in->Height;
			f.Falloff = in->Falloff;
			f.Distance = in->Distance;
			fog.Enabled = in->Enabled != 0;
			GameWorld::SetFog(fog);
		};
		t.GetSkyStrength = [] { return GameWorld::GetSkyStrength(); };
		t.SetSkyStrength = [](float s) { GameWorld::SetSkyStrength(s); };
		t.GetSkyRotation = [] { return GameWorld::GetSkyRotation(); };
		t.SetSkyRotation = [](float degrees) { GameWorld::SetSkyRotation(degrees); };
		t.GetSkyColor = [](float* rgb) { if (rgb) Copy3(GameWorld::GetSkyColor(), rgb); };
		t.SetSkyColor = [](const float* rgb) { if (rgb) GameWorld::SetSkyColor(Vec3Of(rgb)); };
		t.GetTimeOfDay = [] { return GameWorld::GetTimeOfDay(); };
		t.SetTimeOfDay = [](float hour) { GameWorld::SetTimeOfDay(hour); };
		t.GetDayLength = [] { return GameWorld::GetDayLength(); };
		t.SetDayLength = [](float minutes) { GameWorld::SetDayLength(minutes); };
		t.GetSunDirection = [](float* xyz) { if (xyz) Copy3(GameWorld::GetSunDirection(), xyz); };
		t.GetClouds = [](CloudValues* out) {
			if (!out) return;
			const WorldClouds::State state = GameWorld::GetClouds();
			const CloudParams& c = state.Params;
			*out = { state.Enabled ? 1 : 0, c.Coverage, c.Type, c.Density, c.Cirrus, c.Altitude, c.Thickness, { c.Wind.x, c.Wind.y }, c.Shadow };
		};
		t.SetClouds = [](const CloudValues* in) {
			if (!in) return;
			CloudParams c = GameWorld::GetClouds().Params;   // the rest stays as it is
			c.Coverage = in->Coverage;
			c.Type = in->Type;
			c.Density = in->Density;
			c.Cirrus = in->Cirrus;
			c.Altitude = in->Altitude;
			c.Thickness = in->Thickness;
			c.Wind = { in->Wind[0], in->Wind[1] };
			c.Shadow = in->Shadow;
			GameWorld::SetClouds(in->Enabled != 0, c);
		};
		t.GetCloudLook = [](CloudLook* out) {
			if (!out) return;
			const CloudParams c = GameWorld::GetClouds().Params;
			for (int i = 0; i < 3; i++) { out->Color[i] = c.Color[i]; out->AbsorptionColor[i] = c.AbsorptionColor[i]; }
			out->Absorption = c.Absorption;
			out->Variation = c.Variation;
		};
		t.SetCloudLook = [](const CloudLook* in) {
			if (!in) return;
			const auto state = GameWorld::GetClouds();
			CloudParams c = state.Params;
			for (int i = 0; i < 3; i++) { c.Color[i] = std::max(in->Color[i], 0.0f); c.AbsorptionColor[i] = std::clamp(in->AbsorptionColor[i], 0.0f, 1.0f); }
			c.Absorption = std::clamp(in->Absorption, 0.0f, 1.0f);
			c.Variation = std::clamp(in->Variation, 0.0f, 1.0f);
			GameWorld::SetClouds(state.Enabled, c);
		};
		t.GetStorm = [](StormValues* out) {
			if (!out) return;
			const CloudParams c = GameWorld::GetClouds().Params;
			*out = { c.Lightning, c.LightningPower, c.Thunder };
		};
		t.SetStorm = [](const StormValues* in) {
			if (!in) return;
			const auto state = GameWorld::GetClouds();
			CloudParams c = state.Params;
			c.Lightning = std::max(in->Lightning, 0.0f);
			c.LightningPower = std::max(in->Power, 0.0f);
			c.Thunder = std::max(in->Thunder, 0.0f);
			GameWorld::SetClouds(state.Enabled, c);
		};
		t.StrikeLightning = [](const float* xyz, float power) { if (xyz) GameWorld::StrikeLightning(Vec3Of(xyz), power); };
		RegisterService("Lunex.World", &t);
	}

}
