#include "stpch.h"
#include "NetReplication.h"

#include "Animation/Graph/AnimGraphInstance.h"
#include "Cinematics/SequenceProperties.h"
#include "NetBuffer.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Scripting/Runtime/GameWorld.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace Lunex::NetReplication {

	using Net::Blob;
	using Net::Reader;
	using Net::Writer;

	void Track::Push(double time, uint32_t sequence, Blob value) {
		if (sequence <= Sequence && Sequence != 0) return;
		Sequence = sequence;
		if (!Keys.empty() && Keys.back().Time >= time) { Keys.back().Value = std::move(value); return; }
		Keys.push_back({ time, std::move(value) });
		while (Keys.size() > 64) Keys.pop_front();
	}

	namespace {
		// "Shape Key:Smile" -> the property and what it is of
		const Cinematics::PropertyDef* Find(const std::string& text, std::string& param) {
			const size_t colon = text.find(':');
			param = colon == std::string::npos ? std::string() : text.substr(colon + 1);
			const Cinematics::PropertyDef* def = Cinematics::FindProperty(colon == std::string::npos ? text : text.substr(0, colon));
			return def && !def->OfSequence() && def->Get && def->Set && def->Count() <= 4 ? def : nullptr;
		}

		void WriteHalf(Writer& w, float v) { w.U16(glm::packHalf1x16(std::isfinite(v) ? v : 0.0f)); }
		float ReadHalf(Reader& r) { return glm::unpackHalf1x16(r.U16()); }

		const Anim::AnimGraphDocument* GraphOf(const AnimatorComponent& a) {
			return a.GraphRun.Instance && a.GraphRun.Instance->Document() ? a.GraphRun.Instance->Document().get() : nullptr;
		}

		// ---- Animator ----

		void GatherAnimator(const AnimatorComponent& a, Slots& out) {
			if (const Anim::AnimGraphDocument* graph = GraphOf(a)) {
				const auto& values = a.GraphRun.Instance->Values();
				Writer triggers;
				for (size_t i = 0; i < graph->Parameters.size() && i < values.size() && i < kMostParameters; ++i) {
					const Anim::ParamType type = graph->Parameters[i].Type;
					if (type == Anim::ParamType::Trigger) {
						triggers.U8(static_cast<uint8_t>(i));
						triggers.U8(a.GraphRun.Instance->TimesFired(i));
						continue;
					}
					Writer w;
					if (type == Anim::ParamType::Bool) w.U8(values[i].x != 0.0f ? 1 : 0);
					else if (type == Anim::ParamType::Int) w.U32(static_cast<uint32_t>(static_cast<int32_t>(values[i].x)));
					else for (int c = 0; c < (type == Anim::ParamType::Vector ? 3 : 1); ++c) WriteHalf(w, values[i][c]);
					out[static_cast<uint8_t>(kParameters + i)] = w.Data();
				}
				if (triggers.Size()) out[kTriggers] = triggers.Data();
			}
			else {
				Writer w;
				w.U16(static_cast<uint16_t>(std::clamp(a.ClipIndex, 0, 0xFFFF)));
				w.U8(static_cast<uint8_t>((a.Playing ? 1 : 0) | (a.Loop ? 2 : 0)));
				WriteHalf(w, a.Speed);
				out[kClip] = w.Data();
			}
			if (a.Montages.Count) {
				const auto& m = a.Montages;
				Writer w;
				w.U8(m.Count);
				w.U8(static_cast<uint8_t>((m.Stop ? 1 : 0) | (m.Settings.Loop ? 2 : 0)));
				w.Str(m.Clip);
				w.Str(m.Settings.Slot);
				WriteHalf(w, m.Settings.Rate);
				WriteHalf(w, m.Settings.BlendIn);
				WriteHalf(w, m.Settings.BlendOut);
				WriteHalf(w, m.Settings.Start);
				w.Str(m.Settings.Sections);
				w.Str(m.Settings.StartSection);
				out[kMontage] = w.Data();
			}
		}

		void ApplyParameter(AnimatorComponent& a, const Anim::GraphParameter& parameter, const Blob& now, const Blob* next, float k) {
			const auto read = [&](const Blob& blob) {
				Reader r(blob);
				glm::vec3 v(0.0f);
				if (parameter.Type == Anim::ParamType::Bool) v.x = static_cast<float>(r.U8());
				else if (parameter.Type == Anim::ParamType::Int) v.x = static_cast<float>(static_cast<int32_t>(r.U32()));
				else for (int c = 0; c < (parameter.Type == Anim::ParamType::Vector ? 3 : 1); ++c) v[c] = ReadHalf(r);
				return v;
			};
			glm::vec3 v = read(now);
			if (next && (parameter.Type == Anim::ParamType::Float || parameter.Type == Anim::ParamType::Vector)) v = glm::mix(v, read(*next), k);
			if (parameter.Type == Anim::ParamType::Vector) a.SetVectorParameter(parameter.Name, v);
			else a.SetParameter(parameter.Name, v.x);
		}

		void ApplyTriggers(AnimatorComponent& a, const Anim::AnimGraphDocument& graph, const Blob& now, const Blob& before, bool any) {
			if (!any) return;   // the ones pulled before this machine came
			Reader r(now), old(before);
			while (!r.AtEnd() && r.Ok()) {
				const uint8_t i = r.U8(), count = r.U8();
				const uint8_t oldIndex = old.U8(), oldCount = old.U8();
				if (!r.Ok() || !old.Ok() || oldIndex != i || count == oldCount || i >= graph.Parameters.size()) continue;
				a.SetParameter(graph.Parameters[i].Name, 1.0f);
			}
		}

		void ApplyMontage(AnimatorComponent& a, const Blob& now, bool any) {
			Reader r(now);
			r.U8();
			const uint8_t flags = r.U8();
			Anim::MontageSettings m;
			const std::string clip = r.Str();
			m.Slot = r.Str();
			m.Rate = ReadHalf(r); m.BlendIn = ReadHalf(r); m.BlendOut = ReadHalf(r); m.Start = ReadHalf(r);
			m.Sections = r.Str();
			m.StartSection = r.Str();
			m.Loop = (flags & 2) != 0;
			if (!r.Ok()) return;
			if (flags & 1) { if (any) a.StopMontage(m.Slot); }
			else if (any || m.Loop) a.PlayMontage(clip, m);   // (one that ended before this machine came is not played)
		}

		// ---- What broke ----

		void GatherCuts(Entity entity, Slots& out) {
			auto* system = entity.GetScene()->GetSystem<DestructionSystem>();
			if (!system) return;
			DestructionSystem::Damage damage;
			if (!system->GetDamage(entity, damage)) return;
			constexpr size_t kChunk = 200;
			for (size_t at = 0, slot = 0; at < damage.Cut.size() && slot < kMostCuts; at += kChunk, ++slot)
				out[static_cast<uint8_t>(kCuts + slot)] = Blob(damage.Cut.begin() + at, damage.Cut.begin() + std::min(at + kChunk, damage.Cut.size()));
			Writer w;
			w.Vec3(damage.Point);
			w.Vec3(damage.Impulse);
			w.F32(damage.Radius);
			out[kHit] = w.Data();
		}

		void ApplyCuts(Entity entity, std::map<uint8_t, Track>& tracks) {
			auto* system = entity.GetScene()->GetSystem<DestructionSystem>();
			if (!system) return;
			DestructionSystem::Damage damage;
			for (uint8_t slot = 0; slot < kMostCuts; ++slot) {
				auto it = tracks.find(static_cast<uint8_t>(kCuts + slot));
				if (it == tracks.end()) break;
				damage.Cut.insert(damage.Cut.end(), it->second.Applied.begin(), it->second.Applied.end());
			}
			if (auto it = tracks.find(kHit); it != tracks.end()) {
				Reader r(it->second.Applied);
				damage.Point = r.Vec3();
				damage.Impulse = r.Vec3();
				damage.Radius = r.F32();
			}
			system->SetDamage(entity, damage);
		}

		// ---- How the ground changed: a list that only grows, so only its last piece is sent again ----

		constexpr size_t kEditBytes = 1 + 4 * 4, kEditsInSlot = 14;

		void GatherGround(const TerrainComponent& terrain, Slots& out) {
			for (size_t at = 0, slot = 0; at < terrain.Edits.size() && slot < kMostGrounds; at += kEditsInSlot, ++slot) {
				Writer w;
				for (size_t i = at; i < std::min(at + kEditsInSlot, terrain.Edits.size()); ++i) {
					const Terrain::TerrainEdit& edit = terrain.Edits[i];
					w.U8(static_cast<uint8_t>(edit.What));
					w.F32(edit.At.x); w.F32(edit.At.y); w.F32(edit.Radius); w.F32(edit.Amount);
				}
				out[static_cast<uint8_t>(kGround + slot)] = w.Data();
			}
		}

		void ApplyGround(TerrainComponent& terrain, std::map<uint8_t, Track>& tracks) {
			size_t index = 0;
			for (uint8_t slot = 0; slot < kMostGrounds; ++slot) {
				auto it = tracks.find(static_cast<uint8_t>(kGround + slot));
				if (it == tracks.end()) return;
				Reader r(it->second.Applied);
				const size_t count = it->second.Applied.size() / kEditBytes;
				for (size_t i = 0; i < count; ++i, ++index) {
					Terrain::TerrainEdit edit;
					edit.What = static_cast<Terrain::TerrainEdit::Kind>(std::min<uint8_t>(r.U8(), 2));
					edit.At.x = r.F32(); edit.At.y = r.F32(); edit.Radius = r.F32(); edit.Amount = r.F32();
					if (!r.Ok()) return;
					if (index < terrain.Edits.size()) continue;   // done already
					Terrain::ApplyEdit(terrain.Heights, edit);
					terrain.Edits.push_back(edit);
				}
				if (count < kEditsInSlot) return;   // (the next piece may have come before the rest of this one)
			}
		}

		// ---- Whole structures: the same program on both sides (NetSession compares its version) ----

		template<typename T>
		Blob Bytes(const T& value) {
			static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= Net::StateSender::kMostSlotBytes);
			Blob blob(sizeof(T));
			std::memcpy(blob.data(), &value, sizeof(T));
			return blob;
		}
		template<typename T>
		bool From(const Blob& blob, T& value) {
			if (blob.size() != sizeof(T)) return false;
			std::memcpy(&value, blob.data(), sizeof(T));
			return true;
		}
	}

	void Gather(Entity entity, Slots& out) {
		const auto& object = entity.GetComponent<NetworkObjectComponent>();
		for (size_t i = 0; i < object.SyncProperties.size() && i < kMostProperties; ++i) {
			std::string param;
			const Cinematics::PropertyDef* def = Find(object.SyncProperties[i], param);
			float v[4]{};
			if (!def || !def->Has(entity) || !def->Get(entity, param, v)) continue;
			Writer w;
			if (def->Steps()) w.U8(v[0] >= 0.5f ? 1 : 0);
			else for (int c = 0; c < def->Count(); ++c) w.F32(v[c]);
			out[static_cast<uint8_t>(kProperties + i)] = w.Data();
		}
		if (object.SyncAnimator && entity.HasComponent<AnimatorComponent>()) GatherAnimator(entity.GetComponent<AnimatorComponent>(), out);
		out[kHidden] = Blob{ static_cast<uint8_t>(entity.HasComponent<HiddenComponent>() ? 1 : 0) };
		if (entity.HasComponent<DestructibleComponent>()) GatherCuts(entity, out);
		if (entity.HasComponent<TerrainComponent>()) GatherGround(entity.GetComponent<TerrainComponent>(), out);
	}

	void Apply(Entity entity, std::map<uint8_t, Track>& tracks, double at, double tick) {
		const auto& object = entity.GetComponent<NetworkObjectComponent>();
		bool cuts = false, ground = false;
		for (auto& [slot, track] : tracks) {
			auto& keys = track.Keys;
			while (keys.size() >= 2 && keys[1].Time <= at) keys.pop_front();
			if (keys.empty() || (keys.front().Time > at && track.Any)) continue;
			const Blob& now = keys.front().Value;
			const bool changed = !track.Any || now != track.Applied;
			// Towards the next one. A value that did not change for a while was not sent: it starts one tick before
			const Blob* next = nullptr;
			float k = 0.0f;
			if (keys.size() >= 2) {
				const double from = std::max(keys.front().Time, keys[1].Time - tick * 1.5);
				k = static_cast<float>(std::clamp((at - from) / std::max(1e-6, keys[1].Time - from), 0.0, 1.0));
				if (k > 0.0f) next = &keys[1].Value;
			}

			if (slot < kProperties + kMostProperties) {
				const size_t i = slot - kProperties;
				std::string param;
				const Cinematics::PropertyDef* def = i < object.SyncProperties.size() ? Find(object.SyncProperties[i], param) : nullptr;
				if (!def || !def->Has(entity)) continue;
				float v[4]{};
				Reader r(now);
				if (def->Steps()) { if (!changed) continue; v[0] = static_cast<float>(r.U8()); }
				else {
					Reader n(next ? *next : now);
					for (int c = 0; c < def->Count(); ++c) { v[c] = r.F32(); if (next) v[c] = glm::mix(v[c], n.F32(), k); }
				}
				if (!r.Ok()) continue;
				def->Set(entity, param, v);
			}
			else if (slot >= kParameters && slot <= kClip) {
				if (!object.SyncAnimator || !entity.HasComponent<AnimatorComponent>()) continue;
				auto& a = entity.GetComponent<AnimatorComponent>();
				const Anim::AnimGraphDocument* graph = GraphOf(a);
				if (slot == kMontage) { if (changed) ApplyMontage(a, now, track.Any); }
				else if (slot == kClip) {
					if (!changed) continue;
					Reader r(now);
					const int clip = r.U16();
					const uint8_t flags = r.U8();
					a.Speed = ReadHalf(r);
					a.Loop = (flags & 2) != 0;
					if (clip != a.ClipIndex) { a.ClipIndex = clip; a.Time = 0.0f; }
					a.Playing = (flags & 1) != 0;
				}
				else if (!graph) continue;   // its graph is not running yet: later
				else if (slot == kTriggers) { if (changed) ApplyTriggers(a, *graph, now, track.Applied, track.Any); }
				else if (const size_t i = slot - kParameters; i < graph->Parameters.size()) ApplyParameter(a, graph->Parameters[i], now, next, k);
			}
			else if (slot == kHidden) {
				const bool hidden = !now.empty() && now[0];
				if (hidden && !entity.HasComponent<HiddenComponent>()) entity.AddComponent<HiddenComponent>();
				else if (!hidden && entity.HasComponent<HiddenComponent>()) entity.RemoveComponent<HiddenComponent>();
			}
			else if (slot >= kGround) ground |= changed;
			else if (slot >= kHit) cuts |= changed;
			if (changed) { track.Applied = now; track.Any = true; }
		}
		if (cuts && entity.HasComponent<DestructibleComponent>()) ApplyCuts(entity, tracks);
		if (ground && entity.HasComponent<TerrainComponent>()) ApplyGround(entity.GetComponent<TerrainComponent>(), tracks);
	}

	// ========================================================================
	// The scene
	// ========================================================================

	namespace {
		double Wrapped(double hours) { hours = std::fmod(hours, 24.0); return hours < 0.0 ? hours + 24.0 : hours; }
		// Hours of the game in a second
		double Pace(float minutes) { return minutes > 0.0f ? 24.0 / (static_cast<double>(minutes) * 60.0) : 0.0; }
	}

	void GatherScene(double serverTime, Slots& out) {
		// The hour it was when the clock of the server was zero: while time flows as it should, it does not change
		const float minutes = GameWorld::GetDayLength();
		const double start = Wrapped(GameWorld::GetTimeOfDay() - Pace(minutes) * serverTime);
		Writer w;
		w.F32(minutes);
		w.U16(static_cast<uint16_t>(std::lround(start * 1000.0) % 24000));
		// (rounding makes it tremble between two values: the last one sent serves)
		Blob& time = out[kTime];
		bool same = false;
		if (time.size() == w.Size()) {
			Reader old(time);
			const float oldMinutes = old.F32();
			const int distance = std::abs(static_cast<int>(old.U16()) - static_cast<int>(std::lround(start * 1000.0) % 24000));
			same = oldMinutes == minutes && std::min(distance, 24000 - distance) <= 5;
		}
		if (!same) time = w.Data();

		const WorldClouds::State clouds = GameWorld::GetClouds();
		Blob cloud = Bytes(clouds.Params);
		cloud.push_back(clouds.Enabled ? 1 : 0);
		out[kClouds] = std::move(cloud);
		const GameWorld::Fog fog = GameWorld::GetFog();
		Blob air = Bytes(fog.Params);
		air.push_back(fog.Enabled ? 1 : 0);
		out[kFog] = std::move(air);
	}

	void ApplyScene(std::map<uint8_t, Track>& tracks, double at) {
		for (auto& [slot, track] : tracks) {
			while (track.Keys.size() >= 2 && track.Keys[1].Time <= at) track.Keys.pop_front();
			if (track.Keys.empty() || (track.Keys.front().Time > at && track.Any)) continue;
			const Blob& now = track.Keys.front().Value;
			const bool changed = !track.Any || now != track.Applied;
			if (slot == kTime) {
				Reader r(now);
				const float minutes = r.F32();
				const double hour = Wrapped(r.U16() / 1000.0 + Pace(minutes) * at);
				if (!r.Ok()) continue;
				if (std::abs(GameWorld::GetDayLength() - minutes) > 1e-4f) GameWorld::SetDayLength(minutes);
				// Both clocks run by themselves: only when they drift apart
				double apart = std::abs(GameWorld::GetTimeOfDay() - hour);
				apart = std::min(apart, 24.0 - apart);
				if (apart > std::max(0.02, Pace(minutes) * 0.5)) GameWorld::SetTimeOfDay(static_cast<float>(hour));
			}
			else if (changed && now.size() > 1) {
				const bool enabled = now.back() != 0;
				const Blob bytes(now.begin(), now.end() - 1);
				CloudParams clouds;
				FogParams fog;
				if (slot == kClouds && From(bytes, clouds)) {
					if (Bytes(GameWorld::GetClouds().Params) != bytes || GameWorld::GetClouds().Enabled != enabled) GameWorld::SetClouds(enabled, clouds);
				}
				else if (slot == kFog && From(bytes, fog)) {
					if (Bytes(GameWorld::GetFog().Params) != bytes || GameWorld::GetFog().Enabled != enabled) GameWorld::SetFog({ enabled, fog });
				}
			}
			if (changed) { track.Applied = now; track.Any = true; }
		}
	}

	bool HasProperty(Entity entity, const std::string& property) {
		std::string param;
		const Cinematics::PropertyDef* def = Find(property, param);
		return def && def->Has(entity);
	}

	std::vector<std::string> PropertiesOf(Entity entity) {
		std::vector<std::string> out;
		for (const Cinematics::PropertyDef& def : Cinematics::Properties()) {
			if (def.OfSequence() || !def.Get || !def.Set || !def.Has || def.Count() > 4 || !def.Has(entity) || def.Group == "Transform") continue;
			if (!def.NeedsParam) { out.push_back(def.Name); continue; }
			if (def.Params) for (const std::string& param : def.Params(entity)) out.push_back(def.Name + ":" + param);
		}
		return out;
	}

}
