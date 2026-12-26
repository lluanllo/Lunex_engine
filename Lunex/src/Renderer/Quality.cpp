#include "stpch.h"
#include "Quality.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace Lunex::Quality {

	namespace {
		// In the order of LNX_QUALITY_FIELDS
		constexpr QualityConfig kPresets[kLevels] = {
			{ 0.5f, 0.6f, 0.4f, 0.35f, 0.5f, 0.67f, 0.67f, 0.4f, 0.6f },
			{ 1.0f, 0.8f, 0.65f, 0.6f, 0.75f, 0.85f, 0.85f, 0.7f, 0.8f },
			{},
			{ 2.0f, 1.5f, 1.5f, 2.0f, 1.5f, 1.0f, 1.0f, 2.0f, 1.25f },
		};

		// Power of two nearest to size * factor
		uint32_t MapSize(uint32_t size, float factor, uint32_t smallest, uint32_t largest) {
			const float wanted = std::max(static_cast<float>(size) * factor, 1.0f);
			return std::clamp(1u << static_cast<uint32_t>(std::lround(std::log2(wanted))), smallest, largest);
		}
	}

	QualityConfig& Get() {
		static QualityConfig s_Config;
		return s_Config;
	}

	QualityConfig Level(int level) { return kPresets[std::clamp(level, 0, kLevels - 1)]; }

	const char* LevelName(const QualityConfig& config) {
		for (int i = 0; i < kLevels; i++)
			if (config == kPresets[i]) return kLevelNames[i];
		return kCustom;
	}

	bool SetLevel(QualityConfig& config, const std::string& name) {
		auto same = [&](const char* level) {
			return name == level || (name.size() == std::char_traits<char>::length(level) && std::equal(name.begin(), name.end(), level,
				[](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }));
		};
		for (int i = 0; i < kLevels; i++)
			if (same(kLevelNames[i])) { config = kPresets[i]; return true; }
		return false;
	}

	bool SetField(QualityConfig& config, const std::string& name, float value) {
		if (name == "QualityLevel") { config = Level(static_cast<int>(value)); return true; }
		#define LNX_X(f) if (name == #f) { config.f = value; return true; }
		LNX_QUALITY_FIELDS(LNX_X)
		#undef LNX_X
		return false;
	}

	int Scaled(int count, float factor) {
		return std::max(static_cast<int>(std::lround(static_cast<float>(count) * std::max(factor, 0.0f))), 1);
	}

	namespace {
		constexpr float kScale[] = { 1.0f, 0.667f, 0.58f, 0.5f, 0.333f };
		constexpr int kModes = 5;
	}

	float UpscaleModeScale(int mode) { return kScale[std::clamp(mode, 0, kModes - 1)]; }

	int UpscaleMode(int chosen, float factor) {
		int mode = std::clamp(chosen, 0, kModes - 1);
		const float wanted = kScale[mode] * factor * 0.97f;   // (0.5 x 0.67 is Ultra Performance)
		while (mode + 1 < kModes && kScale[mode + 1] >= wanted) mode++;
		return mode;
	}

	ShadowConfig Shadows(const ShadowConfig& authored) {
		const QualityConfig& q = Get();
		ShadowConfig c = authored;
		if (q.ShadowResolution != 1.0f) {
			c.DirectionalResolution = MapSize(authored.DirectionalResolution, q.ShadowResolution, 256, 4096);
			c.SpotResolution = MapSize(authored.SpotResolution, q.ShadowResolution, 128, 4096);
			c.PointResolution = MapSize(authored.PointResolution, q.ShadowResolution, 128, 4096);
		}
		c.MaxShadowDistance = std::max(authored.MaxShadowDistance * std::max(q.ShadowDistance, 0.05f), 1.0f);
		return c;
	}

}
