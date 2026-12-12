#include "stpch.h"
#include "ScriptBindings.h"
#include "Scripting/Runtime/GameWorld.h"

// "Lunex.World": GameWorld (fog and sky as the game changes them)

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
		RegisterService("Lunex.World", &t);
	}

}
