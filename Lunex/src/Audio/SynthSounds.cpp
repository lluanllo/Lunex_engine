#include "stpch.h"
#include "SynthSounds.h"

#include "Audio/AudioAsset.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace Lunex::SynthSounds {

	namespace {
		constexpr uint32_t kRate = 44100;
		constexpr float kPi = 3.14159265f;
		using Track = std::vector<float>;

		struct Random {
			std::mt19937 Engine;
			explicit Random(uint32_t seed) : Engine(seed) {}
			// (not the distributions of the library: they differ between compilers)
			float Unit() { return static_cast<float>(Engine() >> 8) / 16777216.0f; }
			float Noise() { return Unit() * 2.0f - 1.0f; }
			float Between(float a, float b) { return a + (b - a) * Unit(); }
			float Octaves(float a, float b) { return a * std::pow(b / a, Unit()); }          // even by octaves
			float Wait(float perSecond) { return -std::log(1.0f - Unit() * 0.9999f) / perSecond; }   // seconds to the next of them
		};

		// Second order filter (RBJ)
		struct Filter {
			enum class Kind { Low, High, Band };
			float B0 = 1, B1 = 0, B2 = 0, A1 = 0, A2 = 0, X1 = 0, X2 = 0, Y1 = 0, Y2 = 0;
			Filter(Kind kind, float hz, float q) { Set(kind, hz, q); }
			void Set(Kind kind, float hz, float q) {
				const float w = 2.0f * kPi * std::clamp(hz, 10.0f, kRate * 0.45f) / kRate, c = std::cos(w), a = std::sin(w) / (2.0f * q), n = 1.0f / (1.0f + a);
				if (kind == Kind::Low) { B1 = (1.0f - c) * n; B0 = B2 = B1 * 0.5f; }
				else if (kind == Kind::High) { B1 = -(1.0f + c) * n; B0 = B2 = -B1 * 0.5f; }
				else { B0 = a * n; B1 = 0.0f; B2 = -B0; }
				A1 = -2.0f * c * n; A2 = (1.0f - a) * n;
			}
			float operator()(float x) {
				const float y = B0 * x + B1 * X1 + B2 * X2 - A1 * Y1 - A2 * Y2;
				X2 = X1; X1 = x; Y2 = Y1; Y1 = y;
				return y;
			}
		};
		using Kind = Filter::Kind;

		// Noise that falls 3 dB each octave (Paul Kellet)
		struct Pink {
			float A = 0, B = 0, C = 0;
			float operator()(float white) {
				A = 0.99765f * A + white * 0.0990460f;
				B = 0.96300f * B + white * 0.2965164f;
				C = 0.57000f * C + white * 1.0526913f;
				return (A + B + C + white * 0.1848f) * 0.25f;
			}
		};

		// A value that wanders between 0 and 1, so many times a second
		struct Wander {
			Random& From;
			float Rate, Now, Next, T = 0.0f;
			Wander(Random& random, float hz) : From(random), Rate(hz / kRate), Now(random.Unit()), Next(random.Unit()) {}
			float operator()() {
				T += Rate;
				if (T >= 1.0f) { T -= 1.0f; Now = Next; Next = From.Unit(); }
				const float s = T * T * (3.0f - 2.0f * T);
				return Now + (Next - Now) * s;
			}
		};

		float Rms(const Track& t) {
			double sum = 0.0;
			for (float v : t) sum += static_cast<double>(v) * v;
			return t.empty() ? 0.0f : static_cast<float>(std::sqrt(sum / static_cast<double>(t.size())));
		}

		// As loud as asked for on average, with its peaks rounded instead of cut
		void Level(Track& t, float rms) {
			const float gain = rms / std::max(Rms(t), 1e-9f);
			for (float& v : t) {
				const float x = v * gain, a = std::abs(x);
				v = a <= 0.6f ? x : std::copysign(0.6f + 0.36f * std::tanh((a - 0.6f) / 0.36f), x);
			}
		}

		// The end of it goes over its beginning: it goes round without a seam
		void Close(Track& t, float seconds) {
			const size_t over = std::min(static_cast<size_t>(seconds * kRate), t.size() / 2), keep = t.size() - over;
			for (size_t i = 0; i < over; i++) {
				const float k = static_cast<float>(i) / static_cast<float>(over) * kPi * 0.5f;
				t[i] = t[i] * std::sin(k) + t[keep + i] * std::cos(k);
			}
			t.resize(keep);
		}

		// The voice of a bubble as it closes: a short note that goes up a little (Minnaert: the smaller, the higher)
		void Bubble(Track& t, size_t at, float hz, float loud, float seconds, float rise) {
			const size_t n = static_cast<size_t>(seconds * 5.0f * kRate);
			float phase = 0.0f;
			for (size_t i = 0; i < n && at + i < t.size(); i++) {
				const float s = static_cast<float>(i) / kRate, x = s / seconds;
				phase += 2.0f * kPi * hz * (1.0f + rise * x) / kRate;
				t[at + i] += loud * std::sin(phase) * std::exp(-x) * std::min(s / 0.0008f, 1.0f);
			}
		}

		Track Fire() {
			Random random(11);
			Track t(static_cast<size_t>(13.0f * kRate));
			// The air it pulls in: a low breath that never keeps still
			Filter low(Kind::Low, 190.0f, 0.7f), lower(Kind::High, 35.0f, 0.7f), air(Kind::Band, 520.0f, 0.5f), hiss(Kind::High, 2600.0f, 0.6f);
			Pink pink;
			Wander flicker(random, 7.0f), breath(random, 1.1f), slow(random, 0.35f);
			for (float& v : t) {
				const float n = pink(random.Noise()), f = flicker(), b = breath(), s = 0.6f + 0.4f * slow();
				v = lower(low(n)) * (0.5f + 0.9f * f * b) * s * 0.85f + air(n) * (0.25f + 0.75f * f) * s * 0.55f + hiss(n) * (0.4f + 0.6f * b) * 0.05f;
			}
			// What bursts in it: many small cracks, a few loud ones, in handfuls
			Wander busy(random, 0.8f);
			std::vector<float> rate(t.size());
			for (float& v : rate) v = busy();
			for (float at = 0.0f; at < 12.9f; at += random.Wait(26.0f)) {
				const size_t from = static_cast<size_t>(at * kRate);
				if (random.Unit() > 0.25f + 0.75f * rate[from]) continue;
				const float loud = 0.15f * std::pow(1.0f - random.Unit() * 0.97f, -0.6f);
				const float seconds = random.Octaves(0.0006f, 0.005f), hz = random.Octaves(900.0f, 7000.0f);
				Filter ring(Kind::Band, hz, random.Between(0.8f, 3.0f));
				const size_t n = static_cast<size_t>(seconds * 7.0f * kRate);
				for (size_t i = 0; i < n && from + i < t.size(); i++)
					t[from + i] += ring(random.Noise() + (i == 0 ? 4.0f : 0.0f)) * std::exp(-static_cast<float>(i) / (seconds * kRate)) * loud * 3.0f;
			}
			// Wood that gives way: a knock with a body
			for (float at = random.Wait(1.3f); at < 12.7f; at += random.Wait(1.3f)) {
				const size_t from = static_cast<size_t>(at * kRate);
				const float hz = random.Octaves(280.0f, 1100.0f), loud = random.Between(0.12f, 0.4f), seconds = random.Between(0.006f, 0.02f);
				Filter body(Kind::Band, hz, 4.0f), snap(Kind::High, 1800.0f, 0.7f);
				const size_t n = static_cast<size_t>(seconds * 7.0f * kRate);
				for (size_t i = 0; i < n && from + i < t.size(); i++) {
					const float x = random.Noise(), s = static_cast<float>(i) / kRate;
					t[from + i] += (body(x) * 3.0f * std::exp(-s / seconds) + snap(x) * std::exp(-s / 0.0015f) * 0.8f) * loud;
				}
			}
			Close(t, 1.0f);
			Level(t, 0.11f);
			return t;
		}

		Track Explosion() {
			Random random(23);
			Track t(static_cast<size_t>(4.5f * kRate));
			Filter crack(Kind::High, 900.0f, 0.7f), body(Kind::Low, 3000.0f, 0.6f), deep(Kind::Low, 120.0f, 0.8f), tail(Kind::Low, 420.0f, 0.6f), rumble(Kind::High, 24.0f, 0.7f);
			Pink pink;
			Wander roll(random, 9.0f), slow(random, 3.0f);
			float phase = 0.0f;
			for (size_t i = 0; i < t.size(); i++) {
				const float s = static_cast<float>(i) / kRate, w = random.Noise(), p = pink(w);
				// (the high part of it dies first: the sound closes as it goes)
				if (i % 32 == 0) { body.Set(Kind::Low, 130.0f + 5200.0f * std::exp(-s / 0.11f), 0.6f); tail.Set(Kind::Low, 90.0f + 520.0f * std::exp(-s / 0.9f), 0.6f); }
				phase += 2.0f * kPi * (27.0f + 70.0f * std::exp(-s / 0.09f)) / kRate;
				const float hit = crack(w) * std::exp(-s / 0.012f) * 0.9f;
				const float blast = body(w) * std::exp(-s / 0.3f) * 2.4f;
				const float thump = std::sin(phase) * std::exp(-s / 0.42f) * 1.1f + deep(w) * std::exp(-s / 0.5f) * 3.0f;
				const float away = tail(p) * std::exp(-s / 1.25f) * (0.35f + 0.9f * roll() * slow()) * 2.6f * std::min(s / 0.05f, 1.0f);
				t[i] = std::tanh(rumble(hit + blast + thump + away) * 1.5f) * std::min(s / 0.0006f, 1.0f);
			}
			// What it threw comes down
			for (float at = 0.5f; at < 3.4f; at += random.Wait(11.0f)) {
				const size_t from = static_cast<size_t>(at * kRate);
				Filter ring(Kind::Band, random.Octaves(500.0f, 4000.0f), 3.0f);
				const float loud = random.Between(0.02f, 0.12f) * std::exp(-(at - 0.5f) / 1.1f), seconds = random.Octaves(0.003f, 0.02f);
				for (size_t k = 0; k < static_cast<size_t>(seconds * 6.0f * kRate) && from + k < t.size(); k++)
					t[from + k] += ring(random.Noise()) * loud * 3.0f * std::exp(-static_cast<float>(k) / (seconds * kRate));
			}
			for (size_t i = 0; i < t.size(); i++) t[i] *= std::min((4.5f - static_cast<float>(i) / kRate) / 0.6f, 1.0f) * 0.92f;
			return t;
		}

		// A brook: hardly anything but bubbles
		Track Stream() {
			Random random(37);
			Track t(static_cast<size_t>(11.0f * kRate));
			Filter band(Kind::Band, 900.0f, 0.4f), top(Kind::Band, 3400.0f, 0.5f);
			Pink pink;
			Wander swell(random, 1.7f), shimmer(random, 9.0f);
			for (float& v : t) {
				const float n = pink(random.Noise());
				v = band(n) * (0.4f + 0.6f * swell()) * 0.10f + top(n) * (0.4f + 0.6f * shimmer()) * 0.07f;
			}
			Wander thick(random, 2.2f);
			std::vector<float> rate(t.size());
			for (float& v : rate) v = thick();
			for (float at = 0.0f; at < 10.95f; at += random.Wait(190.0f)) {
				const size_t from = static_cast<size_t>(at * kRate);
				if (random.Unit() > 0.2f + 0.8f * rate[from]) continue;
				const float hz = random.Octaves(380.0f, 3600.0f);
				Bubble(t, from, hz, 0.05f * std::pow(1.0f - random.Unit() * 0.95f, -0.45f) * std::pow(900.0f / hz, 0.4f), 7.0f / hz + random.Between(0.001f, 0.006f), random.Between(0.0f, 0.12f));
			}
			Close(t, 1.0f);
			Level(t, 0.10f);
			return t;
		}

		// Much water that breaks: a rapid, a fall, a jet
		Track Rush() {
			Random random(53);
			Track t(static_cast<size_t>(11.0f * kRate));
			Filter low(Kind::Band, 260.0f, 0.4f), middle(Kind::Band, 1100.0f, 0.35f), high(Kind::High, 2800.0f, 0.5f), floor(Kind::High, 60.0f, 0.7f);
			Pink pink;
			Wander a(random, 2.3f), b(random, 5.0f), c(random, 0.5f);
			for (float& v : t) {
				const float n = pink(random.Noise());
				v = floor(low(n) * (0.7f + 0.5f * a()) * 0.9f + middle(n) * (0.75f + 0.4f * b()) + high(n) * (0.7f + 0.4f * c()) * 0.45f);
			}
			for (float at = 0.0f; at < 10.95f; at += random.Wait(320.0f)) {
				const float hz = random.Octaves(250.0f, 1800.0f);
				Bubble(t, static_cast<size_t>(at * kRate), hz, random.Between(0.005f, 0.03f), 6.0f / hz, random.Between(0.0f, 0.1f));
			}
			Close(t, 1.0f);
			Level(t, 0.13f);
			return t;
		}

		Track Splash() {
			Random random(71);
			Track t(static_cast<size_t>(1.3f * kRate));
			Filter slap(Kind::Low, 700.0f, 0.7f), spray(Kind::Band, 2600.0f, 0.5f);
			for (size_t i = 0; i < t.size(); i++) {
				const float s = static_cast<float>(i) / kRate, w = random.Noise();
				if (i % 32 == 0) spray.Set(Kind::Band, 1500.0f + 2600.0f * std::exp(-s / 0.2f), 0.5f);
				t[i] = slap(w) * std::exp(-s / 0.035f) * 2.2f + spray(w) * std::exp(-s / 0.16f) * std::min(s / 0.012f, 1.0f) * 1.3f;
			}
			// The air that it took down comes up
			for (float at = 0.04f; at < 1.0f; at += random.Wait(70.0f * std::exp(-at / 0.35f) + 6.0f)) {
				const float hz = random.Octaves(300.0f, 1900.0f);
				Bubble(t, static_cast<size_t>(at * kRate), hz, random.Between(0.05f, 0.22f) * std::exp(-at / 0.4f), 9.0f / hz, random.Between(0.02f, 0.2f));
			}
			float peak = 1e-6f;
			for (float v : t) peak = std::max(peak, std::abs(v));
			for (size_t i = 0; i < t.size(); i++) t[i] *= 0.85f / peak * std::min((1.3f - static_cast<float>(i) / kRate) / 0.3f, 1.0f);
			return t;
		}

		// Thunder is the sound of a channel kilometers long: its parts arrive one after another, each in its own time. `close`: the
		// torn crack of the closest ones; without it only what the air lets through from far
		Track Roll(uint32_t seed, float seconds, bool close) {
			Random random(seed);
			Track t(static_cast<size_t>(seconds * kRate));
			std::vector<float> loud(t.size(), 0.0f);
			// Claps: many at the start, then fewer and softer
			for (float at = close ? 0.0f : 0.15f; at < seconds * 0.8f; at += random.Wait(close ? 7.0f * std::exp(-at / 0.7f) + 1.5f : 2.4f)) {
				const float rise = close ? random.Octaves(0.001f, 0.01f) + at * 0.02f : random.Between(0.08f, 0.35f), fades = random.Between(0.15f, 0.7f) * (close ? 1.0f : 1.5f);
				const float height = random.Between(0.3f, 1.0f) * std::exp(-at / (seconds * 0.3f));
				const size_t from = static_cast<size_t>(at * kRate);
				for (size_t i = from; i < t.size(); i++) {
					const float s = static_cast<float>(i - from) / kRate;
					if (s > fades * 7.0f) break;
					loud[i] += height * std::min(s / rise, 1.0f) * std::exp(-s / fades);
				}
			}
			Filter body(Kind::Low, 200.0f, 0.6f), deep(Kind::Low, 70.0f, 0.8f), tear(Kind::High, 1200.0f, 0.6f), floor(Kind::High, 22.0f, 0.7f);
			Pink pink;
			for (size_t i = 0; i < t.size(); i++) {
				const float s = static_cast<float>(i) / kRate, w = random.Noise(), p = pink(w);
				if (i % 32 == 0) body.Set(Kind::Low, close ? 160.0f + 4200.0f * std::exp(-s / 0.35f) + 500.0f * std::exp(-s / 1.8f) : 110.0f + 160.0f * std::exp(-s / 2.5f), 0.6f);
				float v = body(p) * 2.2f + deep(w) * 2.4f;
				if (close) v += tear(w) * std::exp(-s / 0.22f) * 1.1f;
				t[i] = floor(v * loud[i]);
			}
			float peak = 1e-6f;
			for (float v : t) peak = std::max(peak, std::abs(v));
			for (size_t i = 0; i < t.size(); i++) {
				const float s = static_cast<float>(i) / kRate;
				t[i] = std::tanh(t[i] / peak * (close ? 2.4f : 1.6f)) * 0.95f * std::min(s / 0.001f, 1.0f) * std::min((seconds - s) / 1.5f, 1.0f);
			}
			return t;
		}
		Track Thunder() { return Roll(89, 8.0f, true); }
		Track DistantThunder() { return Roll(97, 11.0f, false); }

		struct Entry { const char* Name; Track (*Make)(); };
		constexpr Entry kSounds[] = { { "Fire", Fire }, { "Explosion", Explosion }, { "Stream", Stream }, { "Rush", Rush }, { "Splash", Splash }, { "Thunder", Thunder }, { "DistantThunder", DistantThunder } };
	}

	const std::vector<std::string>& Names() {
		static const std::vector<std::string> names = [] { std::vector<std::string> n; for (const Entry& e : kSounds) n.push_back(e.Name); return n; }();
		return names;
	}

	bool IsOne(const std::filesystem::path& path) { return path.extension() == kExtension; }

	std::shared_ptr<AudioPcm> Make(const std::string& name) {
		for (const Entry& e : kSounds) {
			if (name != e.Name) continue;
			auto pcm = std::make_shared<AudioPcm>();
			pcm->Channels = 1;
			pcm->SampleRate = kRate;
			pcm->Samples = e.Make();
			pcm->Frames = pcm->Samples.size();
			return pcm;
		}
		return nullptr;
	}

}
