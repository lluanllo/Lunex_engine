#include "stpch.h"
#include "Lightning.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		// ---- The noise of raster/volume/cloud_noise.comp, the same bits ----
		glm::vec3 Hash01(glm::ivec3 c, int period, uint32_t seed) {
			const auto wrap = [period](int v) { return static_cast<uint32_t>(((v % period) + period) % period); };
			glm::uvec3 v = glm::uvec3(wrap(c.x), wrap(c.y), wrap(c.z)) + glm::uvec3(seed, seed * 7u, seed * 13u);
			v = v * 1664525u + 1013904223u;
			v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
			v ^= v >> 16u;
			v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
			return glm::vec3(v) * (1.0f / 4294967295.0f);
		}

		float Worley(glm::vec3 p, int freq, uint32_t seed) {
			p *= static_cast<float>(freq);
			const glm::ivec3 cell(glm::floor(p));
			const glm::vec3 f = p - glm::vec3(cell);
			float d2 = 1.0f;
			for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
				const glm::ivec3 o(x, y, z);
				const glm::vec3 d = glm::vec3(o) + Hash01(cell + o, freq, seed) - f;
				d2 = std::min(d2, glm::dot(d, d));
			}
			return 1.0f - std::sqrt(d2);
		}

		float Perlin(glm::vec3 p, int freq, uint32_t seed) {
			p *= static_cast<float>(freq);
			const glm::ivec3 c(glm::floor(p));
			const glm::vec3 f = p - glm::vec3(c), u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
			float v[8];
			for (int i = 0; i < 8; i++) {
				const glm::ivec3 o(i & 1, (i >> 1) & 1, i >> 2);
				v[i] = glm::dot(Hash01(c + o, freq, seed) * 2.0f - 1.0f, f - glm::vec3(o));
			}
			return glm::mix(glm::mix(glm::mix(v[0], v[1], u.x), glm::mix(v[2], v[3], u.x), u.y), glm::mix(glm::mix(v[4], v[5], u.x), glm::mix(v[6], v[7], u.x), u.y), u.z);
		}

		float PerlinFbm(const glm::vec3& p, int freq, int octaves, uint32_t seed) {
			float sum = 0.0f, amp = 1.0f, norm = 0.0f;
			for (int i = 0; i < octaves; i++) { sum += amp * Perlin(p, freq, seed + static_cast<uint32_t>(i) * 17u); norm += amp; amp *= 0.55f; freq *= 2; }
			return sum / norm;
		}

		// Numbers of a strike, 0 to 1
		struct Dice {
			uint64_t State;
			float operator()() {
				State += 0x9E3779B97F4A7C15ull;
				uint64_t z = State;
				z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
				z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
				return static_cast<float>((z ^ (z >> 31)) >> 40) / 16777216.0f;
			}
		};

		constexpr float kRepeat = 16000.0f;      // meters: the storm is the same one in every square of this side
		constexpr float kCalledAhead = 0.12f;    // seconds from the call to the light: the renderer gets it ready

		float PerMinute(const CloudParams& c) { return std::clamp(c.Lightning, 0.0f, Lightning::kMostPerMinute); }
		glm::vec3 InTheClouds(const CloudParams& c, const glm::vec2& at, float height) {
			return { at.x, c.Ground + std::max(c.Altitude, 50.0f) + std::max(c.Thickness, 50.0f) * height, at.y };
		}
	}

	float LightningStrike::Brightness() const {
		if (Age < 0.0f || Age > Lightning::kLongest) return 0.0f;
		Dice dice{ Seed * 7919ull + 17ull };
		const int strokes = 2 + static_cast<int>(dice() * 3.99f);
		float light = 0.0f, at = 0.0f;
		for (int i = 0; i < strokes; i++) {
			const float height = i == 0 ? 1.0f : 0.35f + 0.65f * dice(), fades = 0.03f + 0.05f * dice();
			if (Age >= at) light = std::max(light, height * std::exp(-(Age - at) / fades));
			at += 0.05f + 0.11f * dice();
		}
		return light * std::min((Lightning::kLongest - Age) / 0.2f, 1.0f);
	}

	namespace Lightning {

		float CloudCover(const CloudParams& c, const glm::vec2& drift, const glm::vec2& at) {
			const glm::vec2 uv = (at - drift) / (std::max(c.WeatherScale, 1.0f) * 1000.0f);
			const glm::vec3 p(uv - glm::floor(uv), 0.137f);
			const uint32_t seed = static_cast<uint32_t>(c.Seed) * 101u;
			const float weather = glm::clamp(0.5f + 1.3f * PerlinFbm(p, 5, 3, seed + 41u) + 0.5f * (Worley(p, 11, seed + 43u) - 0.45f), 0.0f, 1.0f);
			const float from = 1.0f - glm::clamp(c.Coverage, 0.0f, 1.0f) * 1.2f;
			return glm::smoothstep(from, from + 0.5f, weather);
		}

		std::optional<LightningStrike> Plan(const CloudParams& c, const glm::vec2& drift, uint64_t slot, const glm::vec3& eye) {
			Dice dice{ slot * 0x2545F4914F6CDD1Dull + static_cast<uint64_t>(static_cast<uint32_t>(c.Seed)) };
			LightningStrike s;
			s.ID = slot + 1;
			s.Seed = static_cast<uint32_t>(dice() * 16777215.0f);
			s.Power = 0.5f + 0.7f * dice();
			s.Bolt = dice() < 0.55f;
			const float height = 0.1f + 0.2f * dice(), aside = dice() * 6.2831853f, reach = dice() * 0.35f * std::max(c.Altitude, 50.0f);
			// Where the clouds are thick, if a few tries find it
			for (int i = 0; i < 12; i++) {
				glm::vec2 at = glm::vec2(dice(), dice()) * kRepeat;
				at += glm::round((glm::vec2(eye.x, eye.z) - at) / kRepeat) * kRepeat;
				if (CloudCover(c, drift, at) < 0.45f) continue;
				s.At = InTheClouds(c, at, s.Bolt ? 0.06f : height);
				s.Foot = { at.x + std::cos(aside) * reach, c.Ground, at.y + std::sin(aside) * reach };
				return s;
			}
			return std::nullopt;
		}
	}

	void WorldLightning::AdvanceCalled(float seconds) {
		State& s = Get();
		if (!s.Called.empty()) s.Called.front().Age += seconds;
		while (!s.Called.empty() && s.Called.front().Age > Lightning::kLongest) s.Called.pop_front();
	}

	void WorldLightning::Advance(float seconds) {
		State& s = Get();
		AdvanceCalled(seconds);
		const WorldClouds::State& clouds = WorldClouds::Get();
		const float rate = PerMinute(clouds.Params);
		if (!clouds.Enabled || rate <= 0.0f) { s.Next.reset(); s.Slot = UINT64_MAX; return; }
		s.Phase += static_cast<double>(seconds) * rate / 60.0;
		const float lasts = 60.0f / rate;   // seconds of each slot
		const uint64_t slot = static_cast<uint64_t>(std::max(s.Phase, 0.0));
		if (slot != s.Slot) {
			s.Slot = slot;
			s.Next = Lightning::Plan(clouds.Params, clouds.Drift, slot, s.Eye);
		}
		if (!s.Next) return;
		// Not at an even beat: at any moment of its slot that lets it end
		Dice dice{ slot * 31ull + 5ull };
		s.Next->Age = static_cast<float>(s.Phase - static_cast<double>(slot)) * lasts - (0.3f + dice() * std::max(lasts - 0.35f - Lightning::kLongest, 0.0f));
	}

	void WorldLightning::Strike(const glm::vec3& foot, float power) {
		State& s = Get();
		if (s.Called.size() >= 16) return;
		const CloudParams& c = WorldClouds::Get().Params;
		LightningStrike strike;
		strike.ID = (1ull << 63) + ++s.CalledIDs;
		strike.Seed = static_cast<uint32_t>(s.CalledIDs * 2654435761ull);
		Dice dice{ strike.Seed };
		const float turn = dice() * 6.2831853f, reach = dice() * 0.2f * std::max(c.Altitude, 50.0f);
		strike.At = InTheClouds(c, { foot.x + std::cos(turn) * reach, foot.z + std::sin(turn) * reach }, 0.06f);
		strike.Foot = foot;
		strike.Bolt = strike.At.y > foot.y + 10.0f;
		strike.Age = -kCalledAhead;
		strike.Power = std::clamp(power, 0.0f, 10.0f);
		s.Called.push_back(strike);
	}

	const LightningStrike* WorldLightning::Now() {
		const State& s = Get();
		if (!s.Called.empty()) return &s.Called.front();
		return s.Next && s.Next->Age < Lightning::kLongest ? &*s.Next : nullptr;
	}

}
