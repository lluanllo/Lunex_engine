#include "stpch.h"
#include "AudioEngine.h"
#include "SynthSounds.h"
#include "AudioWwise.h"
#include "AudioMusic.h"
#include "SoundGraph.h"
#include "Core/Platform.h"

#include "Project/Project.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#define NOMINMAX
#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <future>
#include <random>

// miniaudio takes wide paths on Windows (any language in the name), narrow UTF-8 ones elsewhere
#ifdef _WIN32
#define LNX_MA_SOUND_INIT_FROM_FILE ma_sound_init_from_file_w
#else
#define LNX_MA_SOUND_INIT_FROM_FILE ma_sound_init_from_file
#endif

namespace Lunex {

	// ============================================================================
	// EFFECT NODE (one per bus, and per occluded voice)
	// ============================================================================

	namespace {
		constexpr float kPi = 3.14159265358979f;
		constexpr uint64_t kWwiseVoice = 1ull << 63;

		float DbToLinear(float db) { return db <= -59.9f ? 0.0f : std::pow(10.0f, db / 20.0f); }
		float LinearToDb(float v) { return v <= 0.001f ? -60.0f : 20.0f * std::log10(v); }

		struct Biquad {
			float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
			float z1[2] = {}, z2[2] = {};
			void Set(bool lowPass, float freq, float rate) {
				const float w = 2.0f * kPi * std::min(freq, rate * 0.49f) / rate, c = std::cos(w), alpha = std::sin(w) / (2.0f * 0.7071f);
				const float a0 = 1.0f + alpha;
				b1 = (lowPass ? 1.0f - c : -(1.0f + c)) / a0;
				b0 = b2 = (lowPass ? (1.0f - c) : (1.0f + c)) * 0.5f / a0;
				a1 = -2.0f * c / a0;
				a2 = (1.0f - alpha) / a0;
			}
			float Run(float x, int ch) {
				const float y = b0 * x + z1[ch];
				z1[ch] = b1 * x - a1 * y + z2[ch];
				z2[ch] = b2 * x - a2 * y;
				return y;
			}
			void Clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }
		};

		// Freeverb (Jezar at Dreampoint, public domain algorithm)
		struct Reverb {
			struct Comb { std::vector<float> Buffer; size_t At = 0; float Store = 0.0f; };
			struct AllPass { std::vector<float> Buffer; size_t At = 0; };
			Comb Combs[2][8];
			AllPass Passes[2][4];
			void Init(float rate) {
				static const int combs[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 }, passes[4] = { 556, 441, 341, 225 };
				for (int ch = 0; ch < 2; ch++) {
					for (int i = 0; i < 8; i++) Combs[ch][i].Buffer.assign(static_cast<size_t>((combs[i] + ch * 23) * rate / 44100.0f) + 1, 0.0f);
					for (int i = 0; i < 4; i++) Passes[ch][i].Buffer.assign(static_cast<size_t>((passes[i] + ch * 23) * rate / 44100.0f) + 1, 0.0f);
				}
			}
			float Run(float in, int ch, float feedback, float damp) {
				float out = 0.0f;
				for (Comb& c : Combs[ch]) {
					const float y = c.Buffer[c.At];
					c.Store = y * (1.0f - damp) + c.Store * damp + 1e-20f;
					c.Buffer[c.At] = in + c.Store * feedback;
					if (++c.At >= c.Buffer.size()) c.At = 0;
					out += y;
				}
				for (AllPass& p : Passes[ch]) {
					const float b = p.Buffer[p.At];
					p.Buffer[p.At] = out + b * 0.5f;
					out = b - out;
					if (++p.At >= p.Buffer.size()) p.At = 0;
				}
				return out;
			}
		};

		struct FxNode {
			ma_node_base Base{};   // first member: miniaudio sees this as the node
			float Rate = 48000.0f;
			bool Full = false;     // reverb / echo buffers

			std::atomic<float> LowPass{ 20000.0f }, HighPass{ 20.0f }, ReverbWet{ 0.0f }, ReverbRoom{ 0.6f }, ReverbDamp{ 0.5f };
			std::atomic<float> EchoWet{ 0.0f }, EchoTime{ 0.3f }, EchoFeedback{ 0.35f }, Threshold{ 0.0f }, Ratio{ 4.0f };
			std::atomic<bool> Limiter{ false };
			std::atomic<float> LevelL{ 0.0f }, LevelR{ 0.0f };

			// Audio thread
			Biquad Low, High;
			float LowNow = 20000.0f, HighNow = 20.0f, WetNow = 0.0f, EchoNow = 0.0f, Envelope = 0.0f, LimitGain = 1.0f;
			Reverb Rev;
			std::vector<float> Echo;
			size_t EchoAt = 0;

			bool Init(ma_engine* engine, bool full);
			void Process(float* samples, uint32_t frames);
		};

		void FxProcess(ma_node* node, const float** in, ma_uint32* inCount, float** out, ma_uint32* outCount) {
			(void)inCount;
			FxNode* fx = reinterpret_cast<FxNode*>(node);
			const uint32_t frames = *outCount;
			if (in && in[0]) std::memcpy(out[0], in[0], frames * 2 * sizeof(float));
			else std::memset(out[0], 0, frames * 2 * sizeof(float));
			fx->Process(out[0], frames);
		}
		ma_node_vtable s_FxVTable = { FxProcess, nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT };

		bool FxNode::Init(ma_engine* engine, bool full) {
			Rate = static_cast<float>(ma_engine_get_sample_rate(engine));
			Full = full;
			if (full) {
				Rev.Init(Rate);
				Echo.assign(static_cast<size_t>(Rate * 2.0f) * 2, 0.0f);
			}
			ma_node_config config = ma_node_config_init();
			const ma_uint32 channels[1] = { 2 };
			config.vtable = &s_FxVTable;
			config.pInputChannels = channels;
			config.pOutputChannels = channels;
			return ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr, &Base) == MA_SUCCESS;
		}

		void FxNode::Process(float* s, uint32_t frames) {
			// Filters: the cut-off glides, set once per block
			LowNow += (LowPass.load(std::memory_order_relaxed) - LowNow) * 0.25f;
			HighNow += (HighPass.load(std::memory_order_relaxed) - HighNow) * 0.25f;
			if (LowNow < 19000.0f) {
				Low.Set(true, std::max(LowNow, 30.0f), Rate);
				for (uint32_t i = 0; i < frames; i++) { s[i * 2] = Low.Run(s[i * 2], 0); s[i * 2 + 1] = Low.Run(s[i * 2 + 1], 1); }
			}
			else Low.Clear();
			if (HighNow > 24.0f) {
				High.Set(false, HighNow, Rate);
				for (uint32_t i = 0; i < frames; i++) { s[i * 2] = High.Run(s[i * 2], 0); s[i * 2 + 1] = High.Run(s[i * 2 + 1], 1); }
			}
			else High.Clear();

			if (Full) {
				const float echo = EchoWet.load(std::memory_order_relaxed);
				if (echo > 0.001f || EchoNow > 0.001f) {
					const size_t size = Echo.size() / 2;
					const size_t delay = std::clamp<size_t>(static_cast<size_t>(EchoTime.load(std::memory_order_relaxed) * Rate), 1, size - 1);
					const float feedback = std::clamp(EchoFeedback.load(std::memory_order_relaxed), 0.0f, 0.95f);
					for (uint32_t i = 0; i < frames; i++) {
						EchoNow += (echo - EchoNow) * 0.0005f;
						const size_t from = (EchoAt + size - delay) % size;
						for (int ch = 0; ch < 2; ch++) {
							const float d = Echo[from * 2 + ch];
							Echo[EchoAt * 2 + ch] = s[i * 2 + ch] + d * feedback;
							s[i * 2 + ch] += d * EchoNow;
						}
						EchoAt = (EchoAt + 1) % size;
					}
				}
				const float wet = ReverbWet.load(std::memory_order_relaxed);
				if (wet > 0.001f || WetNow > 0.001f) {
					const float feedback = 0.7f + std::clamp(ReverbRoom.load(std::memory_order_relaxed), 0.0f, 1.0f) * 0.28f;
					const float damp = std::clamp(ReverbDamp.load(std::memory_order_relaxed), 0.0f, 1.0f) * 0.4f;
					for (uint32_t i = 0; i < frames; i++) {
						WetNow += (wet - WetNow) * 0.0005f;
						const float in = (s[i * 2] + s[i * 2 + 1]) * 0.015f;
						const float l = Rev.Run(in, 0, feedback, damp), r = Rev.Run(in, 1, feedback, damp);
						s[i * 2] += l * 3.0f * WetNow;
						s[i * 2 + 1] += r * 3.0f * WetNow;
					}
				}
				const float threshold = Threshold.load(std::memory_order_relaxed);
				if (threshold < -0.1f) {
					const float ratio = std::max(Ratio.load(std::memory_order_relaxed), 1.0f);
					const float attack = 1.0f - std::exp(-1.0f / (0.005f * Rate)), release = 1.0f - std::exp(-1.0f / (0.12f * Rate));
					for (uint32_t i = 0; i < frames; i++) {
						const float peak = std::max(std::fabs(s[i * 2]), std::fabs(s[i * 2 + 1]));
						Envelope += (peak - Envelope) * (peak > Envelope ? attack : release);
						const float over = 20.0f * std::log10(std::max(Envelope, 1e-5f)) - threshold;
						if (over > 0.0f) {
							const float g = std::pow(10.0f, -over * (1.0f - 1.0f / ratio) / 20.0f);
							s[i * 2] *= g;
							s[i * 2 + 1] *= g;
						}
					}
				}
				if (Limiter.load(std::memory_order_relaxed)) {
					const float release = 1.0f - std::exp(-1.0f / (0.08f * Rate));
					for (uint32_t i = 0; i < frames; i++) {
						const float peak = std::max(std::fabs(s[i * 2]), std::fabs(s[i * 2 + 1]));
						const float need = peak > 0.97f ? 0.97f / peak : 1.0f;
						LimitGain = need < LimitGain ? need : LimitGain + (1.0f - LimitGain) * release;
						s[i * 2] *= LimitGain;
						s[i * 2 + 1] *= LimitGain;
					}
				}
			}

			float l = 0.0f, r = 0.0f;
			for (uint32_t i = 0; i < frames; i++) { l = std::max(l, std::fabs(s[i * 2])); r = std::max(r, std::fabs(s[i * 2 + 1])); }
			const float decay = std::exp(-static_cast<float>(frames) / (0.22f * Rate));
			LevelL.store(std::max(l, LevelL.load(std::memory_order_relaxed) * decay), std::memory_order_relaxed);
			LevelR.store(std::max(r, LevelR.load(std::memory_order_relaxed) * decay), std::memory_order_relaxed);
		}

		// ============================================================================
		// STATE
		// ============================================================================

		struct Bus {
			std::string Name, Parent;
			ma_sound_group Group{};
			FxNode Fx;
			float Duck = 0.0f;      // dB
			float ZoneWet = 0.0f, ZoneRoom = 0.6f, ZoneDamp = 0.5f;
			~Bus() {
				ma_node_detach_output_bus(&Group, 0);
				ma_node_uninit(&Fx.Base, nullptr);
				ma_sound_group_uninit(&Group);
			}
		};

		struct Voice {
			AudioVoice ID = 0;
			Ref<AudioAsset> Asset;
			std::string Name, BusName;
			uint64_t Entity = 0;
			bool Loop = false, Preview = false, Streaming = false, Started = false, Paused = false, AutoPaused = false, Stopping = false;
			float BaseVolume = 1.0f, Volume = 1.0f, BasePitch = 1.0f, Pitch = 1.0f, FadeIn = 0.0f, Delay = 0.0f, Age = 0.0f, SeekTo = -1.0f;
			float Occlusion = 0.0f, OcclusionTarget = 0.0f, OcclusionTimer = 0.0f;
			float ModVolume = 1.0f, ModPitch = 1.0f;   // modulations of the asset
			AudioVoice Cue = 0;                        // the sound graph it is a part of
			Sound::Heard Shape;                        // what the nodes of the graph make of it now
			bool Filtered = false;                     // it can be muffled by them
			uint64_t StartAt = 0, StopAt = 0;          // engine clock, 0 = none
			AudioSpatial Spatial;
			glm::vec3 Position{ 0.0f }, Direction{ 0.0f, 0.0f, -1.0f }, Velocity{ 0.0f };
			std::filesystem::path File;
			AudioSlice Slice;                          // what is played of it
			std::future<std::shared_ptr<AudioPcm>> Loading;
			std::shared_ptr<AudioPcm> Pcm;
			ma_audio_buffer_ref Buffer{};
			ma_sound Sound{};
			std::unique_ptr<FxNode> Occluder;
			bool SoundReady = false, BufferReady = false;
			~Voice() {
				if (SoundReady) ma_sound_uninit(&Sound);
				if (Occluder) ma_node_uninit(&Occluder->Base, nullptr);
				if (BufferReady) ma_audio_buffer_ref_uninit(&Buffer);
			}
		};

		// A sound graph that plays. Its clips are voices of their own; the ID is given out as if it were one
		struct Cue {
			AudioVoice ID = 0;
			Ref<AudioAsset> Asset;
			AudioPlayParams Params;                    // of the clips to come: it moves with SetTransform
			glm::vec3 Velocity{ 0.0f };
			AudioSpatial Spatial;
			std::string BusName;
			std::unique_ptr<Sound::Run> Run;
			double Time = 0.0;                         // of the graph, in seconds: stops while it is paused
			uint64_t LastClock = 0;
			float BaseVolume = 1.0f, BasePitch = 1.0f, Age = 0.0f, Wait = 0.0f;
			bool Loop = false, Paused = false;
		};

		struct State {
			ma_engine Engine{};
			bool Ready = false, Tried = false;
			std::future<bool> Opening;   // opening the device takes most of a second: ahead of the first sound, apart
			std::string Device;
			AudioMixer Mixer;
			std::unordered_map<std::string, std::unique_ptr<Bus>> Buses;
			std::vector<std::unique_ptr<Voice>> Voices;
			std::vector<std::unique_ptr<Cue>> Cues;
			float PreviewDistance = -1.0f;
			std::unordered_map<std::string, double> Lengths;   // seconds of the files of the graphs
			AudioVoice NextID = 1;
			std::unordered_map<std::string, float> Parameters;
			std::unordered_map<uint64_t, std::unordered_map<std::string, float>> EntityParameters;
			std::unordered_map<std::string, std::string> States;
			std::unordered_map<uint64_t, std::unordered_map<std::string, std::string>> Switches;
			std::unordered_map<std::string, std::shared_future<std::shared_ptr<AudioPcm>>> Preloading;
			std::string Snapshot, SnapshotFrom;
			float SnapshotTime = 0.0f, SnapshotLength = 0.0f;
			std::filesystem::path Project;
			std::unordered_map<std::string, std::filesystem::path> Events;
			glm::vec3 ListenerPos{ 0.0f };
			std::function<float(const glm::vec3&, const glm::vec3&)> OcclusionTest;
			bool GamePaused = false, GameRunning = false, PauseAsked = false;
			std::chrono::steady_clock::time_point LastTick{};
		};
		State& S() { static auto& s = *new State(); return s; }   // leaked: the device thread outlives statics

		AudioMixer DefaultMixer() {
			AudioMixer m;
			auto add = [&](const char* name, const char* parent) { AudioBusInfo b; b.Name = name; b.Parent = parent; m.Buses.push_back(b); };
			add("Master", "");
			for (const char* name : { "Music", "SFX", "Voice", "Ambience", "UI" }) add(name, "Master");
			m.Buses[0].Effects.Limiter = true;
			m.Buses.back().IgnorePause = true;
			AudioDuck duck;
			duck.Source = "Voice";
			duck.Target = "Music";
			m.Ducks.push_back(duck);
			return m;
		}

		AudioBusInfo* InfoOf(const std::string& name) {
			for (auto& b : S().Mixer.Buses) if (b.Name == name) return &b;
			return nullptr;
		}
		Bus* BusOf(const std::string& name) {
			auto it = S().Buses.find(name);
			if (it == S().Buses.end()) it = S().Buses.find("Master");
			return it == S().Buses.end() ? nullptr : it->second.get();
		}
		Voice* Find(AudioVoice id) {
			for (auto& v : S().Voices) if (v->ID == id) return v.get();
			return nullptr;
		}
		Cue* FindCue(AudioVoice id) {
			for (auto& c : S().Cues) if (c->ID == id) return c.get();
			return nullptr;
		}
		template<typename F> void EachPart(AudioVoice cue, F&& f) {
			for (auto& v : S().Voices) if (v->Cue == cue && !v->Stopping) f(*v);
		}
		// Is `ancestor` the bus itself or one of its parents?
		bool IsUnder(const std::string& bus, const std::string& ancestor) {
			std::string at = bus;
			for (int i = 0; i < 32 && !at.empty(); i++) {
				if (at == ancestor) return true;
				const AudioBusInfo* info = InfoOf(at);
				if (!info || at == "Master") return false;
				at = info->Parent.empty() ? "Master" : info->Parent;
			}
			return false;
		}
		bool IgnoresPause(const std::string& bus) {
			std::string at = bus;
			for (int i = 0; i < 32 && !at.empty(); i++) {
				const AudioBusInfo* info = InfoOf(at);
				if (!info) return false;
				if (info->IgnorePause) return true;
				if (at == "Master") return false;
				at = info->Parent.empty() ? "Master" : info->Parent;
			}
			return false;
		}

		float PitchVariation(float base, float random) {
			static std::mt19937 rng{ std::random_device{}() };
			return random > 0.0f ? base + std::uniform_real_distribution<float>(-random, random)(rng) : base;
		}

		std::filesystem::path MixerFile() { return Project::GetActive() ? Project::GetActiveProjectDirectory() / "AudioMixer.yaml" : std::filesystem::path(); }

		ma_node* SinkOf(Voice& v) { return v.Occluder ? static_cast<ma_node*>(&v.Occluder->Base) : static_cast<ma_node*>(&v.Sound); }

		// What did not play, for the panel that lists it. Newest first
		struct Drop { AudioDropInfo Info; std::chrono::steady_clock::time_point When; };
		std::vector<Drop> s_Drops;
		void Dropped(const std::string& name, const std::string& reason) {
			const auto now = std::chrono::steady_clock::now();
			auto same = std::find_if(s_Drops.begin(), s_Drops.end(), [&](const Drop& d) { return d.Info.Name == name && d.Info.Reason == reason; });
			Drop drop{ { name, reason }, now };
			if (same != s_Drops.end()) { drop.Info.Times = same->Info.Times + 1; s_Drops.erase(same); }
			s_Drops.insert(s_Drops.begin(), std::move(drop));
			if (s_Drops.size() > 32) s_Drops.pop_back();
		}

		void ApplySpatial(Voice& v) {
			ma_sound_set_spatialization_enabled(&v.Sound, v.Spatial.Enabled ? MA_TRUE : MA_FALSE);
			if (!v.Spatial.Enabled) return;
			ma_attenuation_model model = ma_attenuation_model_inverse;
			if (v.Spatial.Rolloff == AudioRolloff::Linear) model = ma_attenuation_model_linear;
			else if (v.Spatial.Rolloff == AudioRolloff::Exponential) model = ma_attenuation_model_exponential;
			else if (v.Spatial.Rolloff == AudioRolloff::None) model = ma_attenuation_model_none;
			ma_sound_set_attenuation_model(&v.Sound, model);
			ma_sound_set_min_distance(&v.Sound, std::max(v.Spatial.MinDistance, 0.01f));
			ma_sound_set_max_distance(&v.Sound, std::max(v.Spatial.MaxDistance, v.Spatial.MinDistance + 0.01f));
			ma_sound_set_rolloff(&v.Sound, v.Spatial.RolloffFactor);
			ma_sound_set_doppler_factor(&v.Sound, v.Spatial.Doppler * S().Mixer.DopplerFactor);
			const float toRad = kPi / 180.0f;
			ma_sound_set_cone(&v.Sound, v.Spatial.ConeInner * toRad, std::max(v.Spatial.ConeInner, v.Spatial.ConeOuter) * toRad, v.Spatial.ConeOuterGain);
			ma_sound_set_position(&v.Sound, v.Position.x, v.Position.y, v.Position.z);
			ma_sound_set_direction(&v.Sound, v.Direction.x, v.Direction.y, v.Direction.z);
			ma_sound_set_velocity(&v.Sound, v.Velocity.x, v.Velocity.y, v.Velocity.z);
		}

		// Game parameters of the asset's modulations
		void Modulate(Voice& v) {
			v.ModVolume = v.ModPitch = 1.0f;
			if (!v.Asset) return;
			for (const AudioAsset::Modulation& m : v.Asset->Modulations) {
				const float value = m.Map(AudioEngine::GetParameter(m.Parameter, v.Entity));
				if (m.What == AudioAsset::Modulation::Target::Pitch) v.ModPitch *= std::max(value, 0.01f);
				else v.ModVolume *= std::max(value, 0.0f);
			}
		}

		void ApplyVoice(Voice& v) {
			if (!v.SoundReady) return;
			float volume = v.BaseVolume * v.Volume * v.ModVolume * v.Shape.Volume;
			if (v.Spatial.Enabled) volume *= v.Spatial.EdgeFade(glm::length(v.Position - S().ListenerPos));
			volume *= 1.0f - 0.55f * v.Occlusion;
			ma_sound_set_volume(&v.Sound, volume);
			ma_sound_set_pitch(&v.Sound, std::clamp(v.BasePitch * v.Pitch * v.ModPitch * v.Shape.Pitch, 0.01f, 16.0f));
			if (v.Occluder) v.Occluder->LowPass.store(std::min(20000.0f * std::pow(0.035f, v.Occlusion), v.Shape.LowPass), std::memory_order_relaxed);
		}

		// Creates the sound once its data is ready. False = it cannot be played
		bool StartSound(Voice& v) {
			State& s = S();
			Bus* bus = BusOf(v.BusName);
			if (!bus) return false;
			const ma_uint32 flags = v.Spatial.Enabled ? 0 : MA_SOUND_FLAG_NO_SPATIALIZATION;
			ma_result result;
			if (v.Streaming) result = LNX_MA_SOUND_INIT_FROM_FILE(&s.Engine, v.File.c_str(), flags | MA_SOUND_FLAG_STREAM, &bus->Group, nullptr, &v.Sound);
			else {
				if (!v.Pcm || v.Pcm->Frames == 0) return false;
				const AudioSlice::Range range = v.Slice.In(v.Pcm->Frames, v.Pcm->SampleRate);
				if (ma_audio_buffer_ref_init(ma_format_f32, v.Pcm->Channels, v.Pcm->Samples.data() + range.First * v.Pcm->Channels, range.Count, &v.Buffer) != MA_SUCCESS) return false;
				v.Buffer.sampleRate = v.Pcm->SampleRate;
				v.BufferReady = true;
				result = ma_sound_init_from_data_source(&s.Engine, &v.Buffer, flags, &bus->Group, &v.Sound);
			}
			if (result != MA_SUCCESS) return false;
			v.SoundReady = true;
			if (v.Streaming && !v.Slice.IsWhole()) {
				ma_uint64 frames = 0;
				ma_uint32 rate = 0;
				ma_data_source* source = ma_sound_get_data_source(&v.Sound);
				if (ma_data_source_get_length_in_pcm_frames(source, &frames) == MA_SUCCESS && ma_sound_get_data_format(&v.Sound, nullptr, nullptr, &rate, nullptr, 0) == MA_SUCCESS) {
					const AudioSlice::Range range = v.Slice.In(frames, rate);
					ma_data_source_set_range_in_pcm_frames(source, range.First, range.First + range.Count);
					ma_data_source_seek_to_pcm_frame(source, 0);
				}
			}
			if (v.Filtered || (v.Spatial.Enabled && v.Spatial.Occlusion)) {
				v.Occluder = std::make_unique<FxNode>();
				if (v.Occluder->Init(&s.Engine, false)) {
					ma_node_attach_output_bus(&v.Occluder->Base, 0, &bus->Group, 0);
					ma_node_attach_output_bus(&v.Sound, 0, &v.Occluder->Base, 0);
				}
				else v.Occluder.reset();
			}
			ma_sound_set_looping(&v.Sound, v.Loop ? MA_TRUE : MA_FALSE);
			ApplySpatial(v);
			Modulate(v);
			ApplyVoice(v);
			const uint64_t now = ma_engine_get_time_in_pcm_frames(&s.Engine);
			if (v.StartAt > now) ma_sound_set_start_time_in_pcm_frames(&v.Sound, v.StartAt);
			if (v.FadeIn > 0.0f) {
				const auto frames = static_cast<ma_uint64>(v.FadeIn * ma_engine_get_sample_rate(&s.Engine));
				if (v.StartAt > now) ma_sound_set_fade_start_in_pcm_frames(&v.Sound, 0.0f, 1.0f, frames, v.StartAt);
				else ma_sound_set_fade_in_pcm_frames(&v.Sound, 0.0f, 1.0f, frames);
			}
			if (v.SeekTo >= 0.0f) ma_sound_seek_to_second(&v.Sound, v.SeekTo);
			v.AutoPaused = s.GamePaused && !v.Preview && !IgnoresPause(v.BusName);
			if (!v.Paused && !v.AutoPaused) ma_sound_start(&v.Sound);
			v.Started = true;
			return true;
		}

		void LoadMixer() {
			AudioMixer mixer = DefaultMixer();
			const auto file = MixerFile();
			std::error_code ec;
			if (!file.empty() && std::filesystem::exists(file, ec)) {
				try {
					std::ifstream in(file);
					const YAML::Node root = YAML::Load(in)["AudioMixer"];
					if (root && root["Buses"]) {
						mixer.Buses.clear();
						for (const auto& n : root["Buses"]) {
							AudioBusInfo b;
							b.Name = n["Name"].as<std::string>("");
							b.Parent = n["Parent"].as<std::string>("");
							b.VolumeDb = n["Volume"].as<float>(0.0f);
							b.Mute = n["Mute"].as<bool>(false);
							b.IgnorePause = n["IgnorePause"].as<bool>(false);
							AudioBusEffects& e = b.Effects;
							e.LowPass = n["LowPass"].as<float>(e.LowPass);
							e.HighPass = n["HighPass"].as<float>(e.HighPass);
							e.ReverbWet = n["ReverbWet"].as<float>(e.ReverbWet);
							e.ReverbRoom = n["ReverbRoom"].as<float>(e.ReverbRoom);
							e.ReverbDamp = n["ReverbDamp"].as<float>(e.ReverbDamp);
							e.EchoWet = n["EchoWet"].as<float>(e.EchoWet);
							e.EchoTime = n["EchoTime"].as<float>(e.EchoTime);
							e.EchoFeedback = n["EchoFeedback"].as<float>(e.EchoFeedback);
							e.CompressThreshold = n["CompressThreshold"].as<float>(e.CompressThreshold);
							e.CompressRatio = n["CompressRatio"].as<float>(e.CompressRatio);
							e.Limiter = n["Limiter"].as<bool>(e.Limiter);
							if (!b.Name.empty()) mixer.Buses.push_back(b);
						}
						if (mixer.Buses.empty() || mixer.Buses[0].Name != "Master") mixer.Buses.insert(mixer.Buses.begin(), DefaultMixer().Buses[0]);
						mixer.Ducks.clear();
						for (const auto& n : root["Ducks"])
							mixer.Ducks.push_back({ n["Source"].as<std::string>(""), n["Target"].as<std::string>(""), n["Amount"].as<float>(-12.0f), n["Threshold"].as<float>(-40.0f), n["Attack"].as<float>(0.1f), n["Release"].as<float>(0.6f) });
						for (const auto& n : root["Bindings"]) {
							AudioBinding b;
							b.Parameter = n["Parameter"].as<std::string>("");
							b.What = static_cast<AudioBinding::Target>(n["Target"].as<int>(0));
							b.Bus = n["Bus"].as<std::string>("Master");
							b.InMin = n["InMin"].as<float>(0.0f); b.InMax = n["InMax"].as<float>(1.0f);
							b.OutMin = n["OutMin"].as<float>(-60.0f); b.OutMax = n["OutMax"].as<float>(0.0f);
							mixer.Bindings.push_back(b);
						}
						for (const auto& n : root["Snapshots"]) {
							AudioSnapshot snap;
							snap.Name = n["Name"].as<std::string>("");
							for (const auto& m : n["Buses"]) snap.Buses.push_back({ m["Name"].as<std::string>(""), m["Volume"].as<float>(0.0f), m["LowPass"].as<float>(20000.0f), m["ReverbWet"].as<float>(0.0f) });
							mixer.Snapshots.push_back(snap);
						}
						for (const auto& n : root["Attenuations"]) {
							AudioAttenuation a;
							a.Name = n["Name"].as<std::string>("");
							ReadSpatial(n, a.Spatial);
							a.Spatial.Enabled = true;
							if (!a.Name.empty()) mixer.Attenuations.push_back(std::move(a));
						}
						mixer.MaxVoices = std::max(8, root["MaxVoices"].as<int>(128));
						mixer.DopplerFactor = root["Doppler"].as<float>(1.0f);
						if (const YAML::Node w = root["Wwise"]) {
							mixer.WwiseEnabled = w["Enabled"].as<bool>(false);
							mixer.WwiseBanks = w["Banks"].as<std::string>(mixer.WwiseBanks);
							mixer.WwiseLanguage = w["Language"].as<std::string>(mixer.WwiseLanguage);
							for (const auto& b : w["Load"]) mixer.WwiseLoad.push_back(b.as<std::string>(""));
						}
					}
				}
				catch (const YAML::Exception& e) { LNX_LOG_ERROR("AudioMixer.yaml: {0}", e.what()); mixer = DefaultMixer(); }
			}
			S().Mixer = std::move(mixer);
			S().Snapshot.clear();
			S().Parameters.clear();
		}

		// A value of the mixer with the snapshot being blended in
		float Blended(float base, const std::string& bus, float AudioSnapshot::Bus::* field) {
			State& s = S();
			auto value = [&](const std::string& name) {
				for (const auto& snap : s.Mixer.Snapshots)
					if (snap.Name == name) for (const auto& b : snap.Buses) if (b.Name == bus) return b.*field;
				return base;
			};
			const float to = s.Snapshot.empty() ? base : value(s.Snapshot);
			if (s.SnapshotTime >= s.SnapshotLength) return to;
			const float from = s.SnapshotFrom.empty() ? base : value(s.SnapshotFrom);
			return from + (to - from) * (s.SnapshotTime / s.SnapshotLength);
		}

		void UpdateBuses(float dt) {
			State& s = S();
			s.SnapshotTime = std::min(s.SnapshotTime + dt, s.SnapshotLength);
			bool anySolo = false;
			for (const auto& b : s.Mixer.Buses) anySolo |= b.Solo;
			for (const AudioBusInfo& info : s.Mixer.Buses) {
				auto it = s.Buses.find(info.Name);
				if (it == s.Buses.end()) continue;
				Bus& bus = *it->second;

				float duckTarget = 0.0f, attack = 0.1f, release = 0.6f;
				for (const AudioDuck& d : s.Mixer.Ducks) {
					if (d.Target != info.Name) continue;
					auto src = s.Buses.find(d.Source);
					if (src == s.Buses.end()) continue;
					const float level = std::max(src->second->Fx.LevelL.load(), src->second->Fx.LevelR.load());
					if (LinearToDb(level) > d.ThresholdDb && d.AmountDb < duckTarget) duckTarget = d.AmountDb;
					attack = d.Attack;
					release = d.Release;
				}
				const float speed = duckTarget < bus.Duck ? attack : release;
				bus.Duck += (duckTarget - bus.Duck) * (1.0f - std::exp(-dt / std::max(speed * 0.4f, 0.005f)));

				float db = Blended(info.VolumeDb, info.Name, &AudioSnapshot::Bus::VolumeDb) + bus.Duck;
				float low = Blended(info.Effects.LowPass, info.Name, &AudioSnapshot::Bus::LowPass);
				float wet = Blended(info.Effects.ReverbWet, info.Name, &AudioSnapshot::Bus::ReverbWet);
				float pitch = 1.0f;
				for (const AudioBinding& b : s.Mixer.Bindings) {
					if (b.Bus != info.Name) continue;
					auto p = s.Parameters.find(b.Parameter);
					if (p == s.Parameters.end()) continue;
					const float t = std::clamp((p->second - b.InMin) / (b.InMax == b.InMin ? 1.0f : b.InMax - b.InMin), 0.0f, 1.0f);
					const float v = b.OutMin + (b.OutMax - b.OutMin) * t;
					switch (b.What) {
						case AudioBinding::Target::BusVolume: db += v; break;
						case AudioBinding::Target::BusLowPass: low = std::min(low, v); break;
						case AudioBinding::Target::BusReverb: wet = std::max(wet, v); break;
						case AudioBinding::Target::BusPitch: pitch *= std::max(v, 0.01f); break;
					}
				}
				bool silent = info.Mute || db <= -59.9f;
				if (anySolo && !silent) {
					// Solo: the soloed buses, what feeds them and what they feed
					bool heard = false;
					for (const auto& o : s.Mixer.Buses) if (o.Solo && (IsUnder(info.Name, o.Name) || IsUnder(o.Name, info.Name))) heard = true;
					silent = !heard;
				}
				ma_sound_group_set_volume(&bus.Group, silent ? 0.0f : DbToLinear(db));
				ma_sound_group_set_pitch(&bus.Group, pitch);
				FxNode& fx = bus.Fx;
				fx.LowPass.store(low);
				fx.HighPass.store(info.Effects.HighPass);
				const bool zone = bus.ZoneWet > wet;
				fx.ReverbWet.store(std::max(wet, bus.ZoneWet));
				fx.ReverbRoom.store(zone ? bus.ZoneRoom : info.Effects.ReverbRoom);
				fx.ReverbDamp.store(zone ? bus.ZoneDamp : info.Effects.ReverbDamp);
				fx.EchoWet.store(info.Effects.EchoWet);
				fx.EchoTime.store(info.Effects.EchoTime);
				fx.EchoFeedback.store(info.Effects.EchoFeedback);
				fx.Threshold.store(info.Effects.CompressThreshold);
				fx.Ratio.store(info.Effects.CompressRatio);
				fx.Limiter.store(info.Effects.Limiter);
			}
		}

		bool OpenDevice() {
			ma_engine_config config = ma_engine_config_init();
			config.channels = 2;
			config.sampleRate = 48000;
			config.listenerCount = 1;
			// LUNEX_SILENT=1: everything plays, and nothing is heard (tests, machines without a sound card)
			if (!Platform::GetEnv("LUNEX_SILENT").empty()) {
				static ma_context* s_Context = new ma_context();   // (as the state: the device thread outlives statics)
				const ma_backend none[] = { ma_backend_null };
				if (ma_context_init(none, 1, nullptr, s_Context) == MA_SUCCESS) config.pContext = s_Context;
			}
			return ma_engine_init(&config, &S().Engine) == MA_SUCCESS;
		}

		void CheckProject() {
			State& s = S();
			const std::filesystem::path now = Project::GetActive() ? Project::GetActive()->GetProjectPath() : std::filesystem::path();
			if (now == s.Project) return;
			s.Project = now;
			if (!now.empty() && !s.Ready && !s.Tried && !s.Opening.valid()) s.Opening = std::async(std::launch::async, OpenDevice);
			AudioEngine::StopAll(true);
			AudioDecoder::ClearCache();
			s.Lengths.clear();
			Wwise::Stop();
			LoadMixer();
			AudioEngine::RefreshEvents();
			if (s.Ready) AudioEngine::ApplyMixer();
			if (s.Mixer.WwiseEnabled && Wwise::IsBuilt() && Wwise::Start(AudioAsset::Resolve(s.Mixer.WwiseBanks), s.Mixer.WwiseLanguage))
				for (const std::string& bank : s.Mixer.WwiseLoad) Wwise::LoadBank(bank);
		}
	}

	namespace {
		// Gets the data of a voice (now, or in the background) and starts it. `written`: its file, as the asset says it
		AudioVoice Launch(std::unique_ptr<Voice> voice, const std::string& written) {
			State& s = S();
			Voice& v = *voice;
			std::error_code ec;
			if (!SynthSounds::IsOne(v.File) && !std::filesystem::exists(v.File, ec)) {
				LNX_LOG_WARN("Audio: {0} does not exist", v.File.string());
				Dropped(v.Name, "its file does not exist: " + written);
				return 0;
			}
			v.Streaming = v.Streaming && AudioDecoder::IsStreamable(v.File);
			if (!v.Streaming) {
				// Small or already decoded: ready now. The rest is decoded in the background
				const bool small = AudioDecoder::IsStreamable(v.File) && std::filesystem::file_size(v.File, ec) < 400 * 1024;
				if (small || AudioDecoder::IsCached(v.File)) {
					v.Pcm = AudioDecoder::Get(v.File);
					if (!v.Pcm) return 0;
				}
				else v.Loading = std::async(std::launch::async, [file = v.File] { return AudioDecoder::Get(file); });
			}
			if (!v.Loading.valid() && v.Delay <= 0.0f && !(s.GamePaused && !v.Preview && !IgnoresPause(v.BusName)) && !StartSound(v)) return 0;
			const AudioVoice id = v.ID;
			s.Voices.push_back(std::move(voice));
			return id;
		}

		// The oldest one goes when the asset has as many as it may
		void MakeRoom(const AudioAsset& asset, bool preview) {
			State& s = S();
			int instances = 0;
			AudioVoice oldest = 0;
			float age = -1.0f;
			const auto count = [&](AudioVoice id, float of) { instances++; if (of > age) { age = of; oldest = id; } };
			for (auto& v : s.Voices) if (v->Asset.get() == &asset && !v->Cue && !v->Stopping && !v->Preview) count(v->ID, v->Age);
			for (auto& c : s.Cues) if (c->Asset.get() == &asset && !c->Params.Preview) count(c->ID, c->Age);
			if (preview || instances < std::max(asset.MaxInstances, 1) || !oldest) return;
			Dropped(asset.Name, "cut by a newer one: its Max at once is " + std::to_string(std::max(asset.MaxInstances, 1)));
			AudioEngine::Stop(oldest, 0.02f);
		}

		// The least important voice goes when all are in use. False: that is this one
		bool FreeVoice(const AudioAsset& asset) {
			State& s = S();
			if (static_cast<int>(s.Voices.size()) < s.Mixer.MaxVoices) return true;
			Voice* victim = nullptr;
			for (auto& v : s.Voices) {
				if (v->Stopping || v->Preview) continue;
				if (!victim || v->Asset->Priority < victim->Asset->Priority || (v->Asset->Priority == victim->Asset->Priority && v->Age > victim->Age)) victim = v.get();
			}
			const std::string full = "all " + std::to_string(s.Mixer.MaxVoices) + " voices are in use";
			if (!victim || victim->Asset->Priority > asset.Priority) {
				Dropped(asset.Name, full + " by sounds of more priority");
				return false;
			}
			Dropped(victim->Name, "cut for " + asset.Name + ": " + full);
			AudioEngine::Stop(victim->ID, 0.0f);
			return true;
		}

		float PreviewGain(const AudioSpatial& spatial) {
			const float metres = S().PreviewDistance;
			return metres < 0.0f || !spatial.Enabled ? 1.0f : metres > spatial.MaxDistance ? 0.0f : spatial.Gain(metres);
		}

		// ---- Sound graphs ----

		double LengthOf(const std::string& stored) {
			State& s = S();
			const auto known = s.Lengths.find(stored);
			if (known != s.Lengths.end()) return known->second;
			const std::filesystem::path file = AudioAsset::Resolve(stored);
			std::error_code ec;
			double seconds = 0.0;
			if (std::filesystem::exists(file, ec)) seconds = AudioDecoder::IsCached(file) ? (AudioDecoder::Get(file) ? AudioDecoder::Get(file)->Seconds() : 0.0f) : AudioDecoder::Duration(file);
			else {
				LNX_LOG_WARN("Audio: {0} does not exist", file.string());
				Dropped(file.filename().string(), "its file does not exist: " + stored);
			}
			if (seconds > 0.0) s.Lengths[stored] = seconds;   // (one that is missing may appear)
			return seconds;
		}

		Sound::Listening ListenAs(const Cue& c) {
			Sound::Listening in;
			in.Parameter = [entity = c.Params.Entity](const std::string& name) { return AudioEngine::GetParameter(name, entity); };
			in.Switch = [&c](const std::string& group) { return c.Params.Switch.empty() ? AudioEngine::GetSwitch(group, c.Params.Entity) : c.Params.Switch; };
			in.Length = LengthOf;
			in.Distance = c.Params.Preview ? std::max(S().PreviewDistance, 0.0f) : glm::length(c.Params.Position - S().ListenerPos);
			return in;
		}

		void StartPart(Cue& c, Sound::Part& part, const Sound::Listening& in, uint64_t clock) {
			State& s = S();
			part.Begun = true;
			if (!FreeVoice(*c.Asset)) { part.End = c.Time; return; }
			auto voice = std::make_unique<Voice>();
			Voice& v = *voice;
			v.ID = s.NextID++;
			v.Cue = c.ID;
			v.Asset = c.Asset;
			v.Name = c.Asset->Name;
			v.BusName = c.BusName;
			v.Entity = c.Params.Entity;
			v.Preview = c.Params.Preview;
			v.Loop = part.Loop;
			v.Spatial = c.Spatial;
			v.BaseVolume = c.BaseVolume;
			v.BasePitch = c.BasePitch;
			v.Volume = c.Params.Volume;
			if (v.Preview) { v.Volume *= PreviewGain(v.Spatial); v.Spatial.Enabled = false; }
			v.Pitch = c.Params.Pitch;
			v.Position = c.Params.Position;
			v.Direction = c.Params.Direction;
			v.Velocity = c.Velocity;
			v.Paused = c.Paused;
			v.Shape = c.Run->Evaluate(part, std::max(part.Start, c.Time), in);
			for (const Sound::Change& change : part.Changes) v.Filtered |= c.Run->GetProgram().Ops[static_cast<size_t>(change.Op)].What == Sound::Op::Kind::Adjust;
			if (c.Time < 0.05 && part.Start < 0.05) v.FadeIn = c.Params.FadeIn >= 0.0f ? c.Params.FadeIn : c.Asset->FadeIn;
			// To the sample: what goes after another one, or repeats, has no gap
			const double wait = part.Start - c.Time;
			if (wait > 0.0005) v.StartAt = clock + static_cast<uint64_t>(wait * ma_engine_get_sample_rate(&s.Engine));
			v.File = AudioAsset::Resolve(part.File);
			v.Slice = part.Slice;
			v.Streaming = c.Asset->Stream || LengthOf(part.File) > 30.0;
			part.Voice = Launch(std::move(voice), part.File);
			if (!part.Voice) part.End = c.Time;
		}

		// False when it has ended
		bool UpdateCue(Cue& c, float dt) {
			State& s = S();
			const uint64_t clock = ma_engine_get_time_in_pcm_frames(&s.Engine);
			const bool waiting = c.Paused || (s.GamePaused && !c.Params.Preview && !IgnoresPause(c.BusName));
			const double passed = static_cast<double>(clock - std::min(c.LastClock, clock)) / ma_engine_get_sample_rate(&s.Engine);
			c.LastClock = clock;
			if (waiting) return true;
			c.Age += dt;
			if (c.Wait > 0.0f) { c.Wait -= dt; return true; }
			c.Time += passed;

			// The editor changed a number: it is heard at once
			if (const auto now = c.Asset->GetProgram(); now && now.get() != &c.Run->GetProgram()) c.Run->Replace(now);
			const Sound::Listening in = ListenAs(c);
			for (Sound::Part& part : c.Run->Parts()) {
				if (!part.Begun) continue;
				Voice* v = Find(part.Voice);
				if (!v || v->Stopping) { part.End = c.Time; continue; }
				v->Shape = c.Run->Evaluate(part, c.Time, in);
				if (part.Loop) continue;
				if (!v->SoundReady) part.End = std::max(part.End, c.Time + 0.2);   // still being read
				else if (clock >= v->StartAt) {
					const double left = AudioEngine::GetLength(v->ID) - AudioEngine::GetPosition(v->ID);
					const Bus* bus = BusOf(v->BusName);
					const double speed = static_cast<double>(ma_sound_get_pitch(&v->Sound)) * (bus ? ma_sound_group_get_pitch(&bus->Group) : 1.0f);
					// (what it was going to be is exact to the sample, this only to the block: it is for when the pitch moves)
					if (const double end = c.Time + left / std::max(speed, 0.01); std::abs(end - part.End) > 0.03) part.End = end;
				}
			}
			c.Run->Step(c.Time, in);
			for (Sound::Part& part : c.Run->Parts()) if (!part.Begun && part.Start <= c.Time + 0.12) StartPart(c, part, in, clock);
			if (!c.Run->Done()) return true;
			if (!c.Loop) return false;
			c.Run = std::make_unique<Sound::Run>(c.Asset->GetProgram(), static_cast<uint32_t>(s.NextID++));
			c.Time = 0.0;
			return c.Asset->GetProgram() && !c.Asset->GetProgram()->Files.empty();
		}

		AudioVoice PlayCue(const Ref<AudioAsset>& asset, const std::shared_ptr<Sound::Program>& program, const AudioPlayParams& params) {
			State& s = S();
			if (program->Files.empty()) return 0;
			MakeRoom(*asset, params.Preview);
			auto cue = std::make_unique<Cue>();
			Cue& c = *cue;
			c.ID = s.NextID++;
			c.Asset = asset;
			c.Params = params;
			c.Spatial = params.Spatial.value_or(AudioEngine::SpatialOf(*asset));
			c.BusName = params.Bus.empty() ? asset->Bus : params.Bus;
			c.Loop = params.Loop.value_or(asset->Loop);
			c.BaseVolume = std::max(PitchVariation(asset->Volume, asset->VolumeRandom), 0.0f);
			c.BasePitch = std::max(PitchVariation(asset->Pitch, asset->PitchRandom), 0.01f);
			c.Wait = params.Preview ? 0.0f : asset->Delay;
			c.LastClock = ma_engine_get_time_in_pcm_frames(&s.Engine);
			if (params.StartAt > c.LastClock) c.Wait += static_cast<float>(params.StartAt - c.LastClock) / static_cast<float>(ma_engine_get_sample_rate(&s.Engine));
			c.Run = std::make_unique<Sound::Run>(program, static_cast<uint32_t>(c.ID * 2654435761u));
			// What comes later is read meanwhile
			if (!asset->Stream) for (const std::string& file : program->Files) if (LengthOf(file) <= 30.0) AudioEngine::Preload(AudioAsset::Resolve(file));
			s.Cues.push_back(std::move(cue));
			const AudioVoice id = c.ID;
			if (UpdateCue(c, 0.0f)) return id;
			std::erase_if(s.Cues, [id](const auto& other) { return other->ID == id; });
			return 0;
		}
	}

	// ============================================================================
	// LIFETIME
	// ============================================================================

	bool AudioEngine::Init() {
		State& s = S();
		if (s.Ready || s.Tried) return s.Ready;
		s.Tried = true;
		if (!(s.Opening.valid() ? s.Opening.get() : OpenDevice())) {
			LNX_LOG_ERROR("Audio: no sound device could be opened");
			return false;
		}
		ma_device* device = ma_engine_get_device(&s.Engine);
		s.Device = device ? device->playback.name : "";
		s.Ready = true;
		if (s.Mixer.Buses.empty()) s.Mixer = DefaultMixer();
		ApplyMixer();
		LNX_LOG_INFO("Audio: {0}, {1} Hz", s.Device, ma_engine_get_sample_rate(&s.Engine));
		return true;
	}

	void AudioEngine::Shutdown() {
		State& s = S();
		Wwise::Stop();
		if (s.Opening.valid() && s.Opening.get()) s.Ready = true;
		if (!s.Ready) return;
		ma_engine_stop(&s.Engine);
		s.Cues.clear();
		s.Voices.clear();
		s.Buses.clear();
		ma_engine_uninit(&s.Engine);
		s.Ready = false;
	}

	bool AudioEngine::IsReady() { return S().Ready; }
	const char* AudioEngine::GetDeviceName() { return S().Device.c_str(); }
	uint32_t AudioEngine::GetSampleRate() { return S().Ready ? ma_engine_get_sample_rate(&S().Engine) : 0; }

	void AudioEngine::Update(float dt) {
		State& s = S();
		CheckProject();
		Wwise::Update();
		if (!s.Ready) return;
		AudioMusic::Update(dt);
		const uint64_t clock = ma_engine_get_time_in_pcm_frames(&s.Engine);

		const bool stalled = s.GameRunning && std::chrono::steady_clock::now() - s.LastTick > std::chrono::milliseconds(350);
		s.GamePaused = s.GameRunning && (s.PauseAsked || stalled);
		UpdateBuses(dt);
		for (size_t i = 0; i < s.Cues.size();) {
			if (UpdateCue(*s.Cues[i], dt)) i++;
			else s.Cues.erase(s.Cues.begin() + static_cast<ptrdiff_t>(i));
		}
		for (size_t i = 0; i < s.Voices.size();) {
			Voice& v = *s.Voices[i];
			bool done = false;
			const bool waiting = s.GamePaused && !v.Preview && !IgnoresPause(v.BusName);
			if (!v.Started) {
				if (v.Stopping) done = true;
				else if (v.Loading.valid()) {
					if (v.Loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) v.Pcm = v.Loading.get();
				}
				if (!done && !v.Loading.valid() && !waiting) {
					v.Delay -= dt;
					if (v.Delay <= 0.0f && !StartSound(v)) done = true;
				}
			}
			else {
				if (waiting != v.AutoPaused) {
					v.AutoPaused = waiting;
					if (waiting) ma_sound_stop(&v.Sound);
					else if (!v.Paused) ma_sound_start(&v.Sound);
				}
				if (!v.Paused && !v.AutoPaused) v.Age += dt;
				if (v.Occluder && v.Spatial.Enabled && v.Spatial.Occlusion && s.OcclusionTest) {
					v.OcclusionTimer -= dt;
					if (v.OcclusionTimer <= 0.0f) {
						v.OcclusionTimer = 0.1f;
						const float d = glm::length(v.Position - s.ListenerPos);
						v.OcclusionTarget = d > 0.05f && d < v.Spatial.MaxDistance ? std::clamp(s.OcclusionTest(s.ListenerPos, v.Position), 0.0f, 1.0f) : 0.0f;
					}
					v.Occlusion += (v.OcclusionTarget - v.Occlusion) * (1.0f - std::exp(-dt * 8.0f));
				}
				if (v.Asset && !v.Asset->Modulations.empty()) Modulate(v);
				ApplyVoice(v);
				if (ma_sound_at_end(&v.Sound) && !v.Loop) done = true;
				if (v.Stopping && !ma_sound_is_playing(&v.Sound) && clock >= v.StartAt) done = true;
				if (v.StopAt && clock >= v.StopAt && !ma_sound_is_playing(&v.Sound)) done = true;
			}
			if (done) s.Voices.erase(s.Voices.begin() + static_cast<ptrdiff_t>(i));
			else i++;
		}
	}

	// ============================================================================
	// PLAYBACK
	// ============================================================================

	AudioSpatial AudioEngine::SpatialOf(const AudioAsset& asset) {
		if (!asset.Attenuation.empty())
			for (const AudioAttenuation& a : GetMixer().Attenuations) if (a.Name == asset.Attenuation) return a.Spatial;
		return asset.Spatial;
	}
	void AudioEngine::SetPreviewDistance(float metres) {
		State& s = S();
		if (s.PreviewDistance == metres) return;
		s.PreviewDistance = metres;
		// What is being heard moves away as well
		for (auto& v : s.Voices) if (v->Preview && v->Asset) v->Volume = PreviewGain(SpatialOf(*v->Asset));
	}
	float AudioEngine::GetPreviewDistance() { return S().PreviewDistance; }
	std::vector<uint64_t> AudioEngine::GetActiveNodes(const AudioAsset& asset) {
		const auto& cues = S().Cues;
		for (auto it = cues.rbegin(); it != cues.rend(); ++it) if ((*it)->Asset.get() == &asset) return (*it)->Run->Active((*it)->Time, ListenAs(**it));
		return {};
	}

	AudioVoice AudioEngine::Play(const Ref<AudioAsset>& asset, const AudioPlayParams& params) {
		if (!asset || !Init()) return 0;
		State& s = S();
		if (const auto program = asset->GetProgram()) return PlayCue(asset, program, params);
		const int index = asset->PickClip(!params.Switch.empty() || asset->SwitchGroup.empty() ? params.Switch : GetSwitch(asset->SwitchGroup, params.Entity));
		if (index < 0) return 0;

		MakeRoom(*asset, params.Preview);
		if (!FreeVoice(*asset)) return 0;

		const AudioAsset::Clip& clip = asset->Clips[static_cast<size_t>(index)];
		auto voice = std::make_unique<Voice>();
		Voice& v = *voice;
		v.ID = s.NextID++;
		v.Asset = asset;
		v.Name = asset->Name;
		v.BusName = params.Bus.empty() ? asset->Bus : params.Bus;
		v.Entity = params.Entity;
		v.Preview = params.Preview;
		v.Loop = params.Loop.value_or(asset->Loop);
		v.Spatial = params.Spatial.value_or(SpatialOf(*asset));
		if (params.Preview) v.Volume *= PreviewGain(v.Spatial);
		if (params.Preview) v.Spatial.Enabled = false;
		v.BaseVolume = std::max(PitchVariation(asset->Volume, asset->VolumeRandom), 0.0f) * clip.Volume;
		v.Volume *= params.Volume;
		v.BasePitch = std::max(PitchVariation(asset->Pitch, asset->PitchRandom), 0.01f);
		v.Pitch = params.Pitch;
		v.FadeIn = params.FadeIn >= 0.0f ? params.FadeIn : asset->FadeIn;
		v.Delay = params.Preview ? 0.0f : asset->Delay;
		v.Position = params.Position;
		v.Direction = params.Direction;
		v.StartAt = params.StartAt;
		v.File = AudioAsset::Resolve(clip.Path);
		v.Slice = params.Slice.value_or(clip.Slice);
		v.Streaming = asset->Stream;
		return Launch(std::move(voice), clip.Path);
	}

	AudioVoice AudioEngine::Play(const std::string& source, const AudioPlayParams& params) {
		if (source.empty()) return 0;
		const std::filesystem::path path = AudioAsset::Resolve(source);
		std::error_code ec;
		if (path.has_extension() && (SynthSounds::IsOne(path) || std::filesystem::exists(path, ec))) return Play(AudioAsset::GetOrLoad(path), params);
		return PostEvent(source, params);
	}

	AudioVoice AudioEngine::PostEvent(const std::string& name, const AudioPlayParams& params) {
		CheckProject();
		if (Wwise::IsRunning()) {
			if (params.Entity) Wwise::SetEntityTransform(params.Entity, params.Position, params.Direction, glm::vec3(0.0f, 1.0f, 0.0f));
			if (const uint32_t id = Wwise::PostEvent(name, params.Entity)) return kWwiseVoice | id;
		}
		const auto file = FindEvent(name);
		if (file.empty()) {
			LNX_LOG_WARN("Audio: there is no event '{0}'", name);
			Dropped(name, "there is no file or event with that name");
			return 0;
		}
		return Play(AudioAsset::GetOrLoad(file), params);
	}

	void AudioEngine::Stop(AudioVoice id, float fade) {
		if (id & kWwiseVoice) { Wwise::StopPlaying(static_cast<uint32_t>(id), static_cast<int>(std::max(fade, 0.0f) * 1000.0f)); return; }
		if (Cue* c = FindCue(id)) {
			// Its clips fade out on their own
			const auto cue = std::find_if(S().Cues.begin(), S().Cues.end(), [c](const auto& other) { return other.get() == c; });
			S().Cues.erase(cue);
			std::vector<AudioVoice> parts;
			EachPart(id, [&](Voice& v) { parts.push_back(v.ID); });
			for (AudioVoice part : parts) Stop(part, fade);
			return;
		}
		Voice* v = Find(id);
		if (!v || v->Stopping) return;
		if (fade < 0.0f) fade = v->Asset ? v->Asset->FadeOut : 0.05f;
		v->Stopping = true;
		v->StartAt = 0;   // scheduled and not started yet: it never will
		if (!v->Started) return;
		if (fade > 0.0f && !v->Paused && !v->AutoPaused) ma_sound_stop_with_fade_in_milliseconds(&v->Sound, static_cast<ma_uint64>(fade * 1000.0f));
		else ma_sound_stop(&v->Sound);
	}

	void AudioEngine::StopAt(AudioVoice id, uint64_t clock, float fade) {
		Voice* v = Find(id);
		if (!v || v->Stopping) return;
		if (!v->Started) { Stop(id, 0.0f); return; }
		const uint64_t frames = static_cast<uint64_t>(std::max(fade, 0.0f) * ma_engine_get_sample_rate(&S().Engine));
		v->StopAt = std::max<uint64_t>(clock, 1);
		ma_sound_set_stop_time_with_fade_in_pcm_frames(&v->Sound, v->StopAt, std::min(frames, v->StopAt));
	}

	uint64_t AudioEngine::GetClock() { return S().Ready ? ma_engine_get_time_in_pcm_frames(&S().Engine) : 0; }

	bool AudioEngine::Preload(const std::filesystem::path& file) {
		if (AudioDecoder::IsCached(file)) return true;
		auto& loading = S().Preloading[file.generic_string()];
		if (!loading.valid()) loading = std::async(std::launch::async, [file] { return AudioDecoder::Get(file); }).share();
		if (loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
		S().Preloading.erase(file.generic_string());
		return true;   // decoded, or it cannot be: Play reports it
	}

	double AudioEngine::GetPosition(AudioVoice id) {
		Voice* v = Find(id);
		if (!v || !v->SoundReady) return 0.0;
		ma_uint64 cursor = 0;
		ma_uint32 rate = 0;
		ma_sound_get_cursor_in_pcm_frames(&v->Sound, &cursor);
		ma_sound_get_data_format(&v->Sound, nullptr, nullptr, &rate, nullptr, 0);
		return rate ? static_cast<double>(cursor) / rate : 0.0;
	}

	double AudioEngine::GetLength(AudioVoice id) {
		Voice* v = Find(id);
		if (!v) return 0.0;
		if (!v->SoundReady) return v->Pcm ? v->Slice.Length(static_cast<double>(v->Pcm->Frames) / std::max(v->Pcm->SampleRate, 1u)) : 0.0;
		ma_uint64 length = 0;
		ma_uint32 rate = 0;
		ma_sound_get_length_in_pcm_frames(&v->Sound, &length);
		ma_sound_get_data_format(&v->Sound, nullptr, nullptr, &rate, nullptr, 0);
		return rate ? static_cast<double>(length) / rate : 0.0;
	}

	void AudioEngine::StopEntity(uint64_t entity, float fade) {
		std::vector<AudioVoice> ids;
		for (auto& c : S().Cues) if (c->Params.Entity == entity && !c->Params.Preview) ids.push_back(c->ID);
		for (auto& v : S().Voices) if (v->Entity == entity && !v->Preview) ids.push_back(v->ID);
		for (AudioVoice id : ids) Stop(id, fade);
		if (Wwise::IsRunning()) Wwise::StopEntity(entity);
	}

	void AudioEngine::StopAll(bool includePreviews) {
		AudioMusic::Forget(includePreviews);
		std::erase_if(S().Cues, [&](const auto& c) { return includePreviews || !c->Params.Preview; });
		std::erase_if(S().Voices, [&](const auto& v) { return includePreviews || !v->Preview; });
		Wwise::StopAll();
		S().GamePaused = false;
	}

	void AudioEngine::StopPreviews() {
		AudioMusic::Forget(true, true);
		std::erase_if(S().Cues, [](const auto& c) { return c->Params.Preview; });
		std::erase_if(S().Voices, [](const auto& v) { return v->Preview; });
	}

	void AudioEngine::SetPaused(AudioVoice id, bool paused) {
		if (Cue* c = FindCue(id)) {
			c->Paused = paused;
			EachPart(id, [&](Voice& part) { SetPaused(part.ID, paused); });
			return;
		}
		Voice* v = Find(id);
		if (!v || v->Paused == paused) return;
		v->Paused = paused;
		if (!v->Started) return;
		if (paused) ma_sound_stop(&v->Sound);
		else if (!v->AutoPaused) ma_sound_start(&v->Sound);
	}

	void AudioEngine::SetVolume(AudioVoice id, float volume) {
		volume = std::max(volume, 0.0f);
		if (Cue* c = FindCue(id)) { c->Params.Volume = volume; EachPart(id, [&](Voice& part) { part.Volume = volume; }); }
		else if (Voice* v = Find(id)) v->Volume = volume;
	}
	void AudioEngine::SetPitch(AudioVoice id, float pitch) {
		pitch = std::max(pitch, 0.01f);
		if (Cue* c = FindCue(id)) { c->Params.Pitch = pitch; EachPart(id, [&](Voice& part) { part.Pitch = pitch; }); }
		else if (Voice* v = Find(id)) v->Pitch = pitch;
	}

	void AudioEngine::SetSpatial(AudioVoice id, const AudioSpatial& spatial) {
		if (Cue* c = FindCue(id)) {
			if (c->Spatial.Enabled == spatial.Enabled) c->Spatial = spatial;
			EachPart(id, [&](Voice& part) { SetSpatial(part.ID, spatial); });
			return;
		}
		Voice* v = Find(id);
		if (!v || v->Spatial == spatial || v->Spatial.Enabled != spatial.Enabled) return;
		v->Spatial = spatial;
		if (v->SoundReady) ApplySpatial(*v);
	}

	void AudioEngine::SetTransform(AudioVoice id, const glm::vec3& position, const glm::vec3& direction, const glm::vec3& velocity) {
		if (Cue* c = FindCue(id)) {
			c->Params.Position = position;
			c->Params.Direction = direction;
			c->Velocity = velocity;
			EachPart(id, [&](Voice& part) { SetTransform(part.ID, position, direction, velocity); });
			return;
		}
		Voice* v = Find(id);
		if (!v) return;
		v->Position = position;
		v->Direction = direction;
		v->Velocity = velocity;
		if (!v->SoundReady || !v->Spatial.Enabled) return;
		ma_sound_set_position(&v->Sound, position.x, position.y, position.z);
		ma_sound_set_direction(&v->Sound, direction.x, direction.y, direction.z);
		ma_sound_set_velocity(&v->Sound, velocity.x, velocity.y, velocity.z);
	}

	void AudioEngine::Seek(AudioVoice id, float seconds) {
		Voice* v = Find(id);
		if (!v) return;
		if (v->SoundReady) ma_sound_seek_to_second(&v->Sound, std::max(seconds, 0.0f));
		else v->SeekTo = std::max(seconds, 0.0f);
	}

	bool AudioEngine::IsPlaying(AudioVoice id) {
		if (id & kWwiseVoice) return Wwise::IsPlaying(static_cast<uint32_t>(id));
		if (FindCue(id)) return true;
		const Voice* v = Find(id);
		return v && !v->Stopping;
	}

	bool AudioEngine::IsHeld(AudioVoice id) {
		if (const Cue* c = FindCue(id)) return c->Paused || (S().GamePaused && !c->Params.Preview && !IgnoresPause(c->BusName));
		const Voice* v = Find(id);
		return v && (!v->Started || v->Paused || v->AutoPaused);
	}

	float AudioEngine::GetTime(AudioVoice id) {
		if (const Cue* c = FindCue(id)) return static_cast<float>(c->Time);
		Voice* v = Find(id);
		float t = 0.0f;
		if (v && v->SoundReady) ma_sound_get_cursor_in_seconds(&v->Sound, &t);
		return t;
	}

	float AudioEngine::GetDuration(AudioVoice id) {
		Voice* v = Find(id);
		float t = 0.0f;
		if (v && v->SoundReady) ma_sound_get_length_in_seconds(&v->Sound, &t);
		return t;
	}

	std::vector<AudioVoiceInfo> AudioEngine::GetVoices() {
		std::vector<AudioVoiceInfo> out;
		for (auto& v : S().Voices) {
			AudioVoiceInfo i;
			i.ID = v->ID; i.Name = v->Name; i.Bus = v->BusName;
			i.Time = GetTime(v->ID);
			i.Duration = GetDuration(v->ID);
			i.Volume = v->BaseVolume * v->Volume * v->ModVolume * v->Shape.Volume;
			i.Pitch = v->BasePitch * v->Pitch * v->ModPitch * v->Shape.Pitch;
			i.Clip = v->File.filename().string();
			i.Distance = v->Spatial.Enabled ? glm::length(v->Position - S().ListenerPos) : 0.0f;
			i.Spatial = v->Spatial.Enabled; i.Loop = v->Loop; i.Paused = v->Paused || v->AutoPaused; i.Streaming = v->Streaming; i.Preview = v->Preview;
			i.Virtual = v->Spatial.Enabled && i.Distance > v->Spatial.MaxDistance;
			i.Heard = i.Volume * v->Spatial.Gain(i.Distance) * (1.0f - 0.55f * v->Occlusion);
			out.push_back(std::move(i));
		}
		return out;
	}

	std::vector<AudioDropInfo> AudioEngine::GetDropped() {
		std::vector<AudioDropInfo> out;
		const auto now = std::chrono::steady_clock::now();
		for (const Drop& d : s_Drops) {
			out.push_back(d.Info);
			out.back().Ago = std::chrono::duration<double>(now - d.When).count();
		}
		return out;
	}
	void AudioEngine::ClearDropped() { s_Drops.clear(); }

	void AudioEngine::SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up, const glm::vec3& velocity) {
		State& s = S();
		s.ListenerPos = position;
		if (Wwise::IsRunning()) Wwise::SetListener(position, forward, up);
		if (!s.Ready) return;
		ma_engine_listener_set_position(&s.Engine, 0, position.x, position.y, position.z);
		ma_engine_listener_set_direction(&s.Engine, 0, forward.x, forward.y, forward.z);
		ma_engine_listener_set_world_up(&s.Engine, 0, up.x, up.y, up.z);
		ma_engine_listener_set_velocity(&s.Engine, 0, velocity.x, velocity.y, velocity.z);
	}

	glm::vec3 AudioEngine::GetListenerPosition() { return S().ListenerPos; }
	void AudioEngine::SetOcclusionTest(std::function<float(const glm::vec3&, const glm::vec3&)> test) { S().OcclusionTest = std::move(test); }
	void AudioEngine::SetGameRunning(bool running) {
		S().GameRunning = running;
		S().LastTick = std::chrono::steady_clock::now();
		if (!running) S().PauseAsked = S().GamePaused = false;
	}
	void AudioEngine::SetGamePaused(bool paused) { S().PauseAsked = paused; }

	// ============================================================================
	// MIXER
	// ============================================================================

	AudioMixer& AudioEngine::GetMixer() {
		CheckProject();
		if (S().Mixer.Buses.empty()) S().Mixer = DefaultMixer();
		return S().Mixer;
	}

	void AudioEngine::ApplyMixer() {
		State& s = S();
		if (!s.Ready) return;
		// Removed buses: their voices go to Master
		std::vector<std::string> gone;
		for (const auto& [name, bus] : s.Buses) if (!InfoOf(name)) gone.push_back(name);

		for (const AudioBusInfo& info : s.Mixer.Buses) {
			auto& slot = s.Buses[info.Name];
			if (slot) continue;
			slot = std::make_unique<Bus>();
			slot->Name = info.Name;
			ma_sound_group_init(&s.Engine, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &slot->Group);
			slot->Fx.Init(&s.Engine, true);
			ma_node_attach_output_bus(&slot->Group, 0, &slot->Fx.Base, 0);
			slot->Parent = "?";
		}
		for (const AudioBusInfo& info : s.Mixer.Buses) {
			Bus& bus = *s.Buses[info.Name];
			std::string parent = info.Name == "Master" ? "" : (info.Parent.empty() || !InfoOf(info.Parent) ? "Master" : info.Parent);
			if (!parent.empty() && (parent == info.Name || IsUnder(parent, info.Name))) parent = "Master";   // no loops
			if (bus.Parent == parent) continue;
			bus.Parent = parent;
			ma_node* target = parent.empty() ? ma_engine_get_endpoint(&s.Engine) : static_cast<ma_node*>(&s.Buses[parent]->Group);
			ma_node_attach_output_bus(&bus.Fx.Base, 0, target, 0);
		}
		for (const std::string& name : gone) {
			for (auto& v : s.Voices) {
				if (v->BusName != name) continue;
				v->BusName = "Master";
				if (v->SoundReady) ma_node_attach_output_bus(SinkOf(*v), 0, &s.Buses["Master"]->Group, 0);
			}
			s.Buses.erase(name);
		}
		UpdateBuses(0.0f);
	}

	void AudioEngine::SaveMixer() {
		const auto file = MixerFile();
		if (file.empty()) { LNX_LOG_WARN("Audio mixer: open a project first"); return; }
		const AudioMixer& m = GetMixer();
		YAML::Emitter out;
		out << YAML::BeginMap << YAML::Key << "AudioMixer" << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1 << YAML::Key << "MaxVoices" << YAML::Value << m.MaxVoices << YAML::Key << "Doppler" << YAML::Value << m.DopplerFactor;
		out << YAML::Key << "Buses" << YAML::BeginSeq;
		for (const AudioBusInfo& b : m.Buses) {
			const AudioBusEffects& e = b.Effects;
			out << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << b.Name << YAML::Key << "Parent" << YAML::Value << b.Parent << YAML::Key << "Volume" << YAML::Value << b.VolumeDb
				<< YAML::Key << "Mute" << YAML::Value << b.Mute << YAML::Key << "IgnorePause" << YAML::Value << b.IgnorePause << YAML::Key << "LowPass" << YAML::Value << e.LowPass
				<< YAML::Key << "HighPass" << YAML::Value << e.HighPass << YAML::Key << "ReverbWet" << YAML::Value << e.ReverbWet << YAML::Key << "ReverbRoom" << YAML::Value << e.ReverbRoom
				<< YAML::Key << "ReverbDamp" << YAML::Value << e.ReverbDamp << YAML::Key << "EchoWet" << YAML::Value << e.EchoWet << YAML::Key << "EchoTime" << YAML::Value << e.EchoTime
				<< YAML::Key << "EchoFeedback" << YAML::Value << e.EchoFeedback << YAML::Key << "CompressThreshold" << YAML::Value << e.CompressThreshold
				<< YAML::Key << "CompressRatio" << YAML::Value << e.CompressRatio << YAML::Key << "Limiter" << YAML::Value << e.Limiter << YAML::EndMap;
		}
		out << YAML::EndSeq << YAML::Key << "Ducks" << YAML::BeginSeq;
		for (const AudioDuck& d : m.Ducks)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Source" << YAML::Value << d.Source << YAML::Key << "Target" << YAML::Value << d.Target << YAML::Key << "Amount" << YAML::Value << d.AmountDb
				<< YAML::Key << "Threshold" << YAML::Value << d.ThresholdDb << YAML::Key << "Attack" << YAML::Value << d.Attack << YAML::Key << "Release" << YAML::Value << d.Release << YAML::EndMap;
		out << YAML::EndSeq << YAML::Key << "Bindings" << YAML::BeginSeq;
		for (const AudioBinding& b : m.Bindings)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Parameter" << YAML::Value << b.Parameter << YAML::Key << "Target" << YAML::Value << static_cast<int>(b.What) << YAML::Key << "Bus" << YAML::Value << b.Bus
				<< YAML::Key << "InMin" << YAML::Value << b.InMin << YAML::Key << "InMax" << YAML::Value << b.InMax << YAML::Key << "OutMin" << YAML::Value << b.OutMin << YAML::Key << "OutMax" << YAML::Value << b.OutMax << YAML::EndMap;
		out << YAML::EndSeq << YAML::Key << "Snapshots" << YAML::BeginSeq;
		for (const AudioSnapshot& s : m.Snapshots) {
			out << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << s.Name << YAML::Key << "Buses" << YAML::BeginSeq;
			for (const auto& b : s.Buses)
				out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << b.Name << YAML::Key << "Volume" << YAML::Value << b.VolumeDb << YAML::Key << "LowPass" << YAML::Value << b.LowPass
					<< YAML::Key << "ReverbWet" << YAML::Value << b.ReverbWet << YAML::EndMap;
			out << YAML::EndSeq << YAML::EndMap;
		}
		out << YAML::EndSeq << YAML::Key << "Attenuations" << YAML::BeginSeq;
		for (const AudioAttenuation& a : m.Attenuations) {
			out << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << a.Name;
			WriteSpatial(out, a.Spatial);
			out << YAML::EndMap;
		}
		out << YAML::EndSeq << YAML::Key << "Wwise" << YAML::BeginMap << YAML::Key << "Enabled" << YAML::Value << m.WwiseEnabled << YAML::Key << "Banks" << YAML::Value << m.WwiseBanks
			<< YAML::Key << "Language" << YAML::Value << m.WwiseLanguage << YAML::Key << "Load" << YAML::Flow << YAML::BeginSeq;
		for (const std::string& b : m.WwiseLoad) out << b;
		out << YAML::EndSeq << YAML::EndMap << YAML::EndMap << YAML::EndMap;
		std::ofstream(file, std::ios::trunc) << out.c_str();
	}

	std::vector<std::string> AudioEngine::GetBusNames() {
		std::vector<std::string> names;
		for (const auto& b : GetMixer().Buses) names.push_back(b.Name);
		return names;
	}

	void AudioEngine::SetBusVolume(const std::string& bus, float db) { if (AudioBusInfo* b = InfoOf(bus)) b->VolumeDb = std::clamp(db, -60.0f, 12.0f); }
	float AudioEngine::GetBusVolume(const std::string& bus) { const AudioBusInfo* b = InfoOf(bus); return b ? b->VolumeDb : 0.0f; }
	void AudioEngine::SetBusMute(const std::string& bus, bool mute) { if (AudioBusInfo* b = InfoOf(bus)) b->Mute = mute; }

	glm::vec2 AudioEngine::GetBusLevel(const std::string& bus) {
		auto it = S().Buses.find(bus);
		return it == S().Buses.end() ? glm::vec2(0.0f) : glm::vec2(it->second->Fx.LevelL.load(), it->second->Fx.LevelR.load());
	}

	void AudioEngine::SetParameter(const std::string& name, float value, uint64_t entity) {
		if (entity) S().EntityParameters[entity][name] = value;
		else S().Parameters[name] = value;
		if (Wwise::IsRunning()) Wwise::SetParameter(name, value, entity);
	}
	float AudioEngine::GetParameter(const std::string& name, uint64_t entity) {
		State& s = S();
		if (entity) {
			if (auto e = s.EntityParameters.find(entity); e != s.EntityParameters.end())
				if (auto it = e->second.find(name); it != e->second.end()) return it->second;
		}
		auto it = s.Parameters.find(name);
		return it == s.Parameters.end() ? 0.0f : it->second;
	}

	void AudioEngine::SetState(const std::string& group, const std::string& value) {
		if (group.empty()) return;
		std::string& state = S().States[group];
		const bool changed = state != value;
		state = value;
		if (Wwise::IsRunning()) Wwise::SetState(group, value);
		if (changed) AudioMusic::OnState(group, value);
	}
	std::string AudioEngine::GetState(const std::string& group) { auto it = S().States.find(group); return it == S().States.end() ? std::string() : it->second; }
	const std::unordered_map<std::string, std::string>& AudioEngine::GetStates() { return S().States; }

	void AudioEngine::SetSwitch(const std::string& group, const std::string& value, uint64_t entity) {
		if (group.empty()) return;
		if (entity) S().Switches[entity][group] = value;
		else SetState(group, value);
		if (Wwise::IsRunning()) Wwise::SetSwitch(group, value, entity);
	}
	std::string AudioEngine::GetSwitch(const std::string& group, uint64_t entity) {
		State& s = S();
		if (entity) {
			if (auto e = s.Switches.find(entity); e != s.Switches.end())
				if (auto it = e->second.find(group); it != e->second.end()) return it->second;
		}
		return GetState(group);
	}

	void AudioEngine::ResetGameState() {
		State& s = S();
		s.Parameters.clear();
		s.EntityParameters.clear();
		s.States.clear();
		s.Switches.clear();
	}
	const std::unordered_map<std::string, float>& AudioEngine::GetParameters() { return S().Parameters; }

	void AudioEngine::SetSnapshot(const std::string& name, float seconds) {
		State& s = S();
		if (name == s.Snapshot) return;
		s.SnapshotFrom = s.Snapshot;
		s.Snapshot = name;
		s.SnapshotTime = 0.0f;
		s.SnapshotLength = std::max(seconds, 0.0f);
	}
	const std::string& AudioEngine::GetSnapshot() { return S().Snapshot; }

	void AudioEngine::SetZoneReverb(const std::string& bus, float wet, float room, float damp) {
		auto it = S().Buses.find(bus);
		if (it == S().Buses.end()) return;
		it->second->ZoneWet = wet;
		it->second->ZoneRoom = room;
		it->second->ZoneDamp = damp;
	}

	void AudioEngine::RefreshEvents() {
		State& s = S();
		s.Events.clear();
		if (!Project::GetActive()) return;
		std::error_code ec;
		for (auto it = std::filesystem::recursive_directory_iterator(Project::GetActiveAssetDirectory(), std::filesystem::directory_options::skip_permission_denied, ec);
			!ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
			if (it->is_regular_file(ec) && it->path().extension() == ".luaudio") s.Events.emplace(it->path().stem().string(), it->path());
	}

	std::filesystem::path AudioEngine::FindEvent(const std::string& name) {
		State& s = S();
		std::error_code ec;
		auto it = s.Events.find(name);
		if (it == s.Events.end() || !std::filesystem::exists(it->second, ec)) {
			// Created since the last scan (at most one scan per second for names that do not exist)
			static std::chrono::steady_clock::time_point s_Last{};
			const auto now = std::chrono::steady_clock::now();
			if (now - s_Last < std::chrono::seconds(1)) return {};
			s_Last = now;
			RefreshEvents();
			it = s.Events.find(name);
		}
		return it == s.Events.end() ? std::filesystem::path() : it->second;
	}

	std::vector<std::string> AudioEngine::GetEventNames() {
		std::vector<std::string> names;
		for (const auto& [name, file] : S().Events) names.push_back(name);
		std::sort(names.begin(), names.end());
		return names;
	}

}
