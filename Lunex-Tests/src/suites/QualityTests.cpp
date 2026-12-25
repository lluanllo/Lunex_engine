// Quality levels: factors over the author's values. A level never changes what the scene asks for,
// High draws exactly it, and a game can name a level and get it back by name
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Quality.h"

#include <cstdio>
#include <string>

namespace Suite_Quality {

	using namespace Lunex;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	int RunSuite() {
		// ---- Names ----
		for (int i = 0; i < Quality::kLevels; i++)
			Check(std::string(Quality::LevelName(Quality::Level(i))) == Quality::kLevelNames[i], "a level is known by its factors");
		Check(std::string(Quality::LevelName(QualityConfig{})) == "High", "the default is High");
		QualityConfig c;
		Check(Quality::SetLevel(c, "low") && c == Quality::Level(0), "a level in any case");
		Check(!Quality::SetLevel(c, "lo") && !Quality::SetLevel(c, "") && c == Quality::Level(0), "an unknown level changes nothing");
		c.VolumeSteps = 0.77f;
		Check(std::string(Quality::LevelName(c)) == Quality::kCustom, "factors of no level are Custom");
		Check(Quality::SetField(c, "QualityLevel", 3.0f) && c == Quality::Level(3) && Quality::SetField(c, "LightProbes", 0.5f) && c.LightProbes == 0.5f &&
			!Quality::SetField(c, "Probes", 1.0f), "a factor by name");

		// ---- Counts ----
		Check(Quality::Scaled(32, 1.0f) == 32 && Quality::Scaled(32, 0.5f) == 16 && Quality::Scaled(1, 0.1f) == 1 && Quality::Scaled(8, -1.0f) == 1, "counts by a factor");

		// ---- Shadows ----
		const QualityConfig before = Quality::Get();
		ShadowConfig authored;
		authored.DirectionalResolution = 2048;
		authored.SpotResolution = 1024;
		authored.MaxShadowDistance = 80.0f;
		Quality::Get() = Quality::Level(2);
		ShadowConfig drawn = Quality::Shadows(authored);
		Check(drawn.DirectionalResolution == 2048 && drawn.SpotResolution == 1024 && drawn.MaxShadowDistance == 80.0f, "High draws what the scene asks for");
		Quality::Get() = Quality::Level(0);
		drawn = Quality::Shadows(authored);
		Check(drawn.DirectionalResolution == 1024 && drawn.SpotResolution == 512 && drawn.MaxShadowDistance < 80.0f, "Low has smaller and nearer shadows");
		Quality::Get().ShadowResolution = 0.8f;
		drawn = Quality::Shadows(authored);
		Check((drawn.DirectionalResolution & (drawn.DirectionalResolution - 1)) == 0, "map sizes are powers of two");
		Quality::Get().ShadowResolution = 100.0f;
		Quality::Get().ShadowDistance = 0.0f;
		drawn = Quality::Shadows(authored);
		Check(drawn.DirectionalResolution == 4096 && drawn.MaxShadowDistance >= 1.0f, "factors out of range stay in what a card can hold");
		Quality::Get() = before;

		// ---- DLSS mode of the path tracer ----
		bool same = true, never = true;
		for (int mode = 0; mode < 5; mode++) {
			same &= Quality::UpscaleMode(mode, 1.0f) == mode;
			for (float f = 0.25f; f <= 1.0f; f += 0.05f) never &= Quality::UpscaleMode(mode, f) >= mode;
		}
		Check(same && never, "the chosen mode at High, and never one of more resolution");
		const float low = Quality::Level(0).TracedResolution, medium = Quality::Level(1).TracedResolution;
		Check(Quality::UpscaleMode(1, low) == 3 && Quality::UpscaleMode(1, medium) == 2 && Quality::UpscaleMode(3, low) == 4 && Quality::UpscaleMode(3, medium) == 3, "Low and Medium");
		Check(Quality::UpscaleMode(-1, 1.0f) == 0 && Quality::UpscaleMode(9, 1.0f) == 4, "modes that do not exist");

		// ---- Upscalers of the rasterizer ----
		bool smaller = Quality::UpscaleModeScale(0) == 1.0f;
		for (int mode = 1; mode < 5; mode++) smaller &= Quality::UpscaleModeScale(mode) < Quality::UpscaleModeScale(mode - 1);
		Check(smaller, "each mode draws fewer pixels than the one before, the first all of them");
		Check(Quality::Level(2).RasterResolution == 1.0f && Quality::UpscaleMode(1, Quality::Level(0).RasterResolution) > 1, "High keeps the chosen mode, Low draws less");

		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("Quality", &Suite_Quality::RunSuite);
