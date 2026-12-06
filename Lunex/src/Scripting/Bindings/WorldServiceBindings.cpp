#include "stpch.h"
#include "ScriptBindings.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/VolumeMedium.h"
#include "Scene/World/World.h"

#include <optional>

// "Lunex.World": scripts move what the renderers draw (WorldVolume, SkyboxRenderer), never the
// World graph of the scene; when the game stops the graph is applied again

namespace Lunex::ScriptBindings {

	namespace {
		struct PlayWorld {
			std::optional<FogParams> Fog;   // what scripts set (from the scene's World Volume the first time)
			bool FogEnabled = false;
			bool Touched = false;
		};
		PlayWorld& Play() { static PlayWorld play; return play; }

		FogParams& Fog() {
			PlayWorld& p = Play();
			if (!p.Fog) {
				const std::optional<FogParams> authored = World::Get().EvaluateFog();
				p.Fog = authored.value_or(FogParams{});
				p.FogEnabled = WorldVolume::Get().Enabled;
			}
			return *p.Fog;
		}

		void Copy3(const glm::vec3& v, float* out) { for (int i = 0; i < 3; i++) out[i] = v[i]; }
		glm::vec3 Vec3Of(const float* v) { return glm::vec3(v[0], v[1], v[2]); }
	}

	void BindWorldService() {
		static WorldService t{};
		t.Size = sizeof(WorldService);
		t.GetFog = [](FogValues* out) {
			if (!out) return;
			const FogParams& f = Fog();
			out->Enabled = Play().FogEnabled ? 1 : 0;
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
			FogParams& f = Fog();
			f.Color = Vec3Of(in->Color);
			f.Density = in->Density;
			f.Anisotropy = in->Anisotropy;
			f.Absorption = Vec3Of(in->Absorption);
			f.Emission = Vec3Of(in->Emission);
			f.EmissionStrength = in->EmissionStrength;
			f.Height = in->Height;
			f.Falloff = in->Falloff;
			f.Distance = in->Distance;
			Play().FogEnabled = in->Enabled != 0;
			Play().Touched = true;
			VolumeMedium medium = VolumeMedium::FromFog(f);
			medium.Enabled = medium.Enabled && Play().FogEnabled;
			WorldVolume::Set(medium);
		};
		t.GetSkyStrength = [] { return SkyboxRenderer::GetIntensity(); };
		t.SetSkyStrength = [](float s) { SkyboxRenderer::SetIntensity(std::max(s, 0.0f)); Play().Touched = true; };
		t.GetSkyRotation = [] { return SkyboxRenderer::GetRotation(); };
		t.SetSkyRotation = [](float degrees) { SkyboxRenderer::SetRotation(degrees); Play().Touched = true; };
		t.GetSkyColor = [](float* rgb) { Copy3(SkyboxRenderer::GetBackgroundColor(), rgb); };
		t.SetSkyColor = [](const float* rgb) {
			if (!rgb) return;
			SkyboxRenderer::SetBackgroundColor(Vec3Of(rgb));
			SkyboxRenderer::ApplyBackgroundClearColor();
			Play().Touched = true;
		};
		RegisterService("Lunex.World", &t);
	}

	void EndWorldPlay() {
		PlayWorld& p = Play();
		if (p.Touched) World::Get().Apply();
		p = PlayWorld{};
	}

}
