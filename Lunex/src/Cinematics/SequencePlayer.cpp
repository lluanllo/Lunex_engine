#include "stpch.h"
#include "SequencePlayer.h"

#include "Audio/AudioEngine.h"
#include "Gameplay/GameEvents.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <glm/gtx/matrix_decompose.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::Cinematics {

	namespace {
		float Smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

		bool Alive(Scene& scene, Entity entity) { return entity && scene.IsEntityValid(entity); }

		Entity ByID(Scene& scene, uint64_t id) {
			if (!id) return {};
			Entity found = scene.GetEntityByUUID(UUID(id));
			return Alive(scene, found) ? found : Entity{};
		}

		constexpr float kNear = 0.51f;   // frames: shots closer than this are one after the other
	}

	// ============================================================================
	// PLAYBACK
	// ============================================================================

	void SequencePlayer::Play() {
		if (!m_Sequence) return;
		if (m_Frame >= m_Sequence->Length && Speed >= 0.0f) { m_Frame = 0.0f; m_Fresh = true; m_Jumped = true; }
		m_Playing = true;
	}

	void SequencePlayer::Pause() {
		m_Playing = false;
		StopSounds(0.05f);
	}

	void SequencePlayer::Seek(Scene& scene, float frame) {
		if (!m_Sequence) return;
		const float to = std::clamp(frame, 0.0f, m_Sequence->Length);
		if (to != m_Frame) m_Held.clear();
		m_Frame = to;
		m_Fresh = to <= 0.0f;   // (the events of frame 0 are still to come)
		m_Jumped = true;
		Apply(scene);
	}

	bool SequencePlayer::Update(Scene& scene, float dt) {
		if (!m_Sequence || !m_Playing) return false;
		// Its own slow motion does not slow it down
		if (m_UsesTime && m_TimeScale > 0.0f) dt /= m_TimeScale;
		const float length = m_Sequence->Length;
		const float from = m_Fresh ? -1.0f : m_Frame;
		float to = m_Frame + dt * Speed * m_Sequence->FrameRate;
		m_Held.clear();
		m_Fresh = false;

		bool ended = false;
		if (to >= length && Speed > 0.0f) {
			FireEvents(scene, from, length, false);
			if (Loop && length > 0.0f) {
				to = std::fmod(to, length);
				FireEvents(scene, -1.0f, to, false);
				m_Jumped = true;
			}
			else { to = length; ended = true; }
		}
		else if (to <= 0.0f && Speed < 0.0f) {
			if (Loop) { to = length + std::fmod(to, length); m_Jumped = true; }
			else { to = 0.0f; ended = true; }
		}
		else if (Speed > 0.0f) FireEvents(scene, from, to, false);
		m_Frame = to;
		if (ended) m_Playing = false;
		Apply(scene);
		return ended;
	}

	void SequencePlayer::Skip(Scene& scene) {
		if (!m_Sequence) return;
		FireEvents(scene, m_Fresh ? -1.0f : m_Frame, m_Sequence->Length, true);
		m_Frame = m_Sequence->Length;
		m_Fresh = false;
		m_Playing = false;
		Apply(scene);
	}

	void SequencePlayer::Apply(Scene& scene) {
		if (!m_Sequence) return;
		ApplyValues(scene);
		ApplyScreen();
		ApplyAnimations(scene);
		ApplySounds(scene, m_Jumped);
		m_Jumped = false;
	}

	// ============================================================================
	// ENTITIES
	// ============================================================================

	void SequencePlayer::Bind(const std::string& binding, Entity entity) {
		if (entity) m_Bound[binding] = static_cast<uint64_t>(entity.GetUUID());
		else m_Bound.erase(binding);
		m_Found.clear();
	}

	Entity SequencePlayer::EntityOf(Scene& scene, uint32_t binding) {
		const Binding* b = m_Sequence && binding ? m_Sequence->FindBinding(binding) : nullptr;
		if (!b) return {};
		if (const auto it = m_Bound.find(b->Name); it != m_Bound.end()) return ByID(scene, it->second);
		if (Entity there = ByID(scene, b->Entity)) return there;
		// Not in this scene: one with its name (a prefab, a scene made from another one)
		if (const auto it = m_Found.find(binding); it != m_Found.end())
			if (Entity there = ByID(scene, it->second); there && there.GetComponent<TagComponent>().Tag == b->Name) return there;
		for (const auto handle : scene.GetAllEntitiesWith<TagComponent>()) {
			Entity e{ handle, &scene };
			if (e.GetComponent<TagComponent>().Tag != b->Name) continue;
			m_Found[binding] = static_cast<uint64_t>(e.GetUUID());
			return e;
		}
		return {};
	}

	// ============================================================================
	// VALUES
	// ============================================================================

	void SequencePlayer::ApplyValues(Scene& scene) {
		for (const Track& track : m_Sequence->Tracks) {
			if (track.Type != TrackType::Property || track.Muted || !track.Binding || !track.HasKeys()) continue;
			const PropertyDef* def = FindProperty(track.Property);
			Entity entity = def && !def->OfSequence() ? EntityOf(scene, track.Binding) : Entity{};
			if (!entity || !def->Has(entity)) continue;
			float now[4] = {};
			if (!def->Get(entity, track.Param, now) && !def->NeedsParam) continue;

			const uint64_t id = static_cast<uint64_t>(entity.GetUUID());
			auto written = std::find_if(m_Written.begin(), m_Written.end(), [&](const Written& w) { return w.Entity == id && w.Property == track.Property && w.Param == track.Param; });
			if (written == m_Written.end()) {
				m_Written.push_back({ id, track.Property, track.Param });
				written = m_Written.end() - 1;
			}
			if (!written->Applied) std::copy(now, now + 4, written->Before);
			written->Applied = true;
			written->Track = track.ID;

			for (int c = 0; c < def->Count(); c++) {
				if (const float* held = Held(track.ID, c)) now[c] = *held;
				else if (static_cast<size_t>(c) < track.Curves.size() && !track.Curves[static_cast<size_t>(c)].Keys.empty())
					now[c] = track.Curves[static_cast<size_t>(c)].Evaluate(m_Frame);
			}
			def->Set(entity, track.Param, now);
			// What it took (it may have limits)
			if (!def->Get(entity, track.Param, written->Now)) std::copy(now, now + 4, written->Now);
		}
	}

	void SequencePlayer::Restore(Scene& scene) {
		for (auto w = m_Written.rbegin(); w != m_Written.rend(); ++w) {
			if (!w->Applied) continue;
			w->Applied = false;
			const PropertyDef* def = FindProperty(w->Property);
			Entity entity = ByID(scene, w->Entity);
			if (def && entity && def->Has(entity)) def->Set(entity, w->Param, w->Before);
		}
		m_Written.clear();
		for (const uint64_t id : m_Animated)
			if (Entity e = ByID(scene, id); e && e.HasComponent<AnimatorComponent>()) e.GetComponent<AnimatorComponent>().ClearCinematic(this);
		m_Animated.clear();
	}

	std::vector<SequencePlayer::Change> SequencePlayer::TakeChanges(Scene& scene) {
		std::vector<Change> changes;
		for (Written& w : m_Written) {
			const PropertyDef* def = w.Applied ? FindProperty(w.Property) : nullptr;
			Entity entity = ByID(scene, w.Entity);
			float now[4] = {};
			if (!def || def->Live || !entity || !def->Has(entity) || !def->Get(entity, w.Param, now)) continue;
			for (int c = 0; c < def->Count(); c++) {
				if (std::abs(now[c] - w.Now[c]) <= 1e-4f * std::max(1.0f, std::abs(w.Now[c]))) continue;
				changes.push_back({ w.Track, c, now[c] });
				w.Now[c] = now[c];
			}
		}
		return changes;
	}

	void SequencePlayer::Keep(uint32_t track, int channel, float value) {
		for (Written& w : m_Written) if (w.Track == track && channel >= 0 && channel < 4) w.Before[channel] = value;
	}

	void SequencePlayer::SetTimeScale(float scale) {
		if (m_Preview) return;
		if (!m_UsesTime) { m_TimeBefore = Scene::GetTimeScale(); m_UsesTime = true; }
		m_TimeScale = std::max(scale, 0.01f);   // (never 0: the sequence would stay there)
		Scene::SetTimeScale(m_TimeScale);
	}

	void SequencePlayer::ApplyScreen() {
		m_Screen = {};
		m_UsesScreen = false;
		for (const Track& track : m_Sequence->Tracks) {
			if (track.Muted) continue;
			if (track.Type == TrackType::Subtitle) {
				if (const Section* s = track.At(m_Frame)) {
					m_Screen.Subtitle = s->Text;
					m_Screen.Speaker = s->Speaker;
					m_Screen.SubtitleAlpha = s->WeightAt(m_Frame);
					m_UsesScreen = true;
				}
				continue;
			}
			if (track.Type != TrackType::Property || track.Binding || !track.HasKeys()) continue;
			const PropertyDef* def = FindProperty(track.Property);
			if (!def || !def->OfSequence()) continue;
			float v[4] = {};
			for (int c = 0; c < def->Count(); c++) {
				v[c] = def->Usual[static_cast<size_t>(c)];
				if (const float* held = Held(track.ID, c)) v[c] = *held;
				else if (static_cast<size_t>(c) < track.Curves.size() && !track.Curves[static_cast<size_t>(c)].Keys.empty()) v[c] = track.Curves[static_cast<size_t>(c)].Evaluate(m_Frame);
			}
			if (def->SetScreen) { def->SetScreen(m_Screen, v); m_UsesScreen = true; }
			else if (def->Name == kTimeScale && m_Playing) SetTimeScale(v[0]);
		}
	}

	// ============================================================================
	// ANIMATIONS
	// ============================================================================

	void SequencePlayer::ApplyAnimations(Scene& scene) {
		std::unordered_set<uint64_t> used;
		for (const Track& track : m_Sequence->Tracks) {
			if (track.Type != TrackType::Animation) continue;
			Entity entity = EntityOf(scene, track.Binding);
			if (!entity || !entity.HasComponent<AnimatorComponent>()) continue;
			auto& animator = entity.GetComponent<AnimatorComponent>();
			const uint64_t id = static_cast<uint64_t>(entity.GetUUID());
			if (used.insert(id).second) animator.ClearCinematic(this);
			m_Animated.insert(id);
			if (track.Muted) continue;
			for (size_t i = 0; i < track.Sections.size(); i++) {
				const Section& s = track.Sections[i];
				// (its last frame belongs to it, unless another one starts there)
				if (m_Frame < s.Start || m_Frame > s.End || (m_Frame == s.End && track.At(m_Frame))) continue;
				float weight = s.WeightAt(m_Frame);
				// Two that overlap cross over the overlap: the first stays whole and the next one comes in over it,
				// so nothing of the pose under them shows through
				for (size_t j = i + 1; j < track.Sections.size(); j++) {
					const Section& next = track.Sections[j];
					if (next.Start < s.End && m_Frame >= next.Start) { weight = s.BlendIn > 0.0f ? std::min((m_Frame - s.Start) / s.BlendIn, 1.0f) : 1.0f; break; }
				}
				for (size_t j = 0; j < i; j++) {
					const Section& before = track.Sections[j];
					if (before.End > s.Start && m_Frame <= before.End) { weight = (m_Frame - s.Start) / std::max(before.End - s.Start, 1e-3f); break; }
				}
				if (m_Frame >= m_Sequence->Length && s.End >= m_Sequence->Length && s.BlendOut <= 0.0f) weight = 1.0f;
				if (weight <= 0.0f) continue;
				const float seconds = s.Offset + (m_Frame - s.Start) / m_Sequence->FrameRate * s.Rate;
				animator.Cinematic.push_back({ this, s.Asset, seconds, s.Loop, Smooth(weight) });
			}
		}
		for (auto it = m_Animated.begin(); it != m_Animated.end();) {
			if (used.count(*it)) { ++it; continue; }
			if (Entity e = ByID(scene, *it); e && e.HasComponent<AnimatorComponent>()) e.GetComponent<AnimatorComponent>().ClearCinematic(this);
			it = m_Animated.erase(it);
		}
	}

	// ============================================================================
	// SOUNDS AND EVENTS
	// ============================================================================

	void SequencePlayer::ApplySounds(Scene& scene, bool jumped) {
		if (jumped) StopSounds(0.03f);
		if (!m_Playing) return;
		std::unordered_set<uint32_t> playing;
		for (const Track& track : m_Sequence->Tracks) {
			if (track.Type != TrackType::Audio || track.Muted) continue;
			Entity entity = EntityOf(scene, track.Binding);
			for (const Section& s : track.Sections) {
				if (m_Frame < s.Start || m_Frame >= s.End || s.Asset.empty()) continue;
				playing.insert(s.ID);
				const float volume = s.Volume * s.WeightAt(m_Frame);
				glm::vec3 position(0.0f), direction(0.0f, 0.0f, -1.0f);
				if (entity) {
					const glm::mat4 world = scene.GetWorldTransform(entity);
					position = glm::vec3(world[3]);
					if (const glm::vec3 z(world[2]); glm::length(z) > 1e-6f) direction = -glm::normalize(z);
				}
				const auto it = m_Sounds.find(s.ID);
				if (it == m_Sounds.end()) {
					AudioPlayParams params;
					params.Volume = volume;
					params.Pitch = std::max(s.Rate, 0.01f);
					params.Loop = s.Loop;
					params.FadeIn = 0.0f;
					params.Preview = m_Preview;
					params.Position = position;
					params.Direction = direction;
					AudioSpatial spatial;
					spatial.Enabled = static_cast<bool>(entity);   // of nobody: the same everywhere
					params.Spatial = spatial;
					if (entity) params.Entity = static_cast<uint64_t>(entity.GetUUID());
					const AudioVoice voice = AudioEngine::Play(s.Asset, params);
					m_Sounds[s.ID] = voice;   // (0 too: it is not tried again)
					if (voice) LNX_LOG_TRACE("Sequence {0}: sound {1} (voice {2})", m_Sequence->Name, s.Asset, voice);
					else LNX_LOG_WARN("Sequence {0}: cannot play the sound {1}", m_Sequence->Name, s.Asset);
					const float at = s.Offset + (m_Frame - s.Start) / m_Sequence->FrameRate * s.Rate;
					if (voice && at > 0.04f) AudioEngine::Seek(voice, at);
				}
				else if (it->second) {
					AudioEngine::SetVolume(it->second, volume);
					if (entity) AudioEngine::SetTransform(it->second, position, direction, glm::vec3(0.0f));
				}
			}
		}
		for (auto it = m_Sounds.begin(); it != m_Sounds.end();) {
			if (playing.count(it->first)) { ++it; continue; }
			if (it->second) AudioEngine::Stop(it->second, 0.05f);
			it = m_Sounds.erase(it);
		}
	}

	void SequencePlayer::StopSounds(float fade) {
		for (const auto& [section, voice] : m_Sounds) if (voice) AudioEngine::Stop(voice, fade);
		m_Sounds.clear();
	}

	void SequencePlayer::FireEvents(Scene& scene, float from, float to, bool onlyAlways) {
		if (m_Preview) return;
		struct Fired { GameEvent Event; uint32_t Binding; bool Everyone; float At; };
		std::vector<Fired> fired;   // (collected first: who hears one may change the sequence)
		for (const Track& track : m_Sequence->Tracks) {
			if (track.Type != TrackType::Event || track.Muted) continue;
			for (const Section& s : track.Sections) {
				if (s.Start <= from || s.Start > to || s.Asset.empty() || (onlyAlways && !s.Always)) continue;
				GameEvent event;
				event.Name = s.Asset;
				event.Text = s.Text;
				event.Value = s.Value;
				fired.push_back({ event, track.Binding, s.Everyone || !track.Binding, s.Start });
			}
		}
		std::stable_sort(fired.begin(), fired.end(), [](const Fired& a, const Fired& b) { return a.At < b.At; });
		for (const Fired& f : fired) {
			if (f.Everyone) GameEvents::Broadcast(scene, f.Event);
			else if (Entity entity = EntityOf(scene, f.Binding)) GameEvents::Send(scene, entity, f.Event);
		}
	}

	void SequencePlayer::Release(Scene& scene) {
		StopSounds(0.1f);
		for (const uint64_t id : m_Animated)
			if (Entity e = ByID(scene, id); e && e.HasComponent<AnimatorComponent>()) e.GetComponent<AnimatorComponent>().ClearCinematic(this);
		m_Animated.clear();
		m_Screen = {};
		m_UsesScreen = false;
		if (m_UsesTime) { Scene::SetTimeScale(m_TimeBefore); m_UsesTime = false; m_TimeScale = 1.0f; }
		if (m_HasCamera) {
			m_HasCamera = false;
			if (Entity game = ByID(scene, m_GameCamera)) scene.SetPrimaryCamera(game);
		}
		if (Entity blend = ByID(scene, m_BlendCamera)) scene.DestroyEntity(blend);
		m_BlendCamera = m_GameCamera = 0;
	}

	// ============================================================================
	// CAMERA
	// ============================================================================

	CameraShot CameraShot::Of(Scene& scene, Entity camera) {
		CameraShot shot;
		const glm::mat4 world = scene.GetWorldTransform(camera);
		glm::mat3 axes(world);
		for (int i = 0; i < 3; i++) axes[i] = glm::length(axes[i]) > 1e-6f ? glm::normalize(axes[i]) : glm::mat3(1.0f)[i];
		shot.Position = glm::vec3(world[3]);
		shot.Rotation = glm::normalize(glm::quat_cast(axes));
		const auto& c = camera.GetComponent<CameraComponent>();
		shot.FieldOfView = c.Camera.GetPerspectiveVerticalFOV();
		shot.DepthOfField = c.DepthOfField;
		shot.FocusDistance = c.FocusDistance;
		shot.FStop = c.FStop;
		return shot;
	}

	CameraShot CameraShot::Mix(const CameraShot& a, const CameraShot& b, float t) {
		CameraShot m;
		m.Position = glm::mix(a.Position, b.Position, t);
		m.Rotation = glm::slerp(a.Rotation, b.Rotation, t);
		m.FieldOfView = glm::mix(a.FieldOfView, b.FieldOfView, t);
		m.DepthOfField = a.DepthOfField || b.DepthOfField;
		// The one that has it in focus comes from (or goes to) a lens so closed that all is sharp
		m.FocusDistance = !a.DepthOfField ? b.FocusDistance : !b.DepthOfField ? a.FocusDistance : glm::mix(a.FocusDistance, b.FocusDistance, t);
		const float closed = 64.0f, fa = a.DepthOfField ? a.FStop : closed, fb = b.DepthOfField ? b.FStop : closed;
		m.FStop = 1.0f / glm::mix(1.0f / std::max(fa, 0.01f), 1.0f / std::max(fb, 0.01f), t);
		return m;
	}

	CameraCut SequencePlayer::Cut(Scene& scene) {
		const Track* track = nullptr;
		if (m_Sequence) for (const Track& t : m_Sequence->Tracks) if (t.Type == TrackType::Camera && !t.Muted) { track = &t; break; }
		if (!track) return {};
		const auto usable = [&](Entity e) { return e && e.HasComponent<CameraComponent>() ? e : Entity{}; };
		const auto game = [&] { return m_HasCamera ? usable(ByID(scene, m_GameCamera)) : scene.GetPrimaryCameraEntity(); };

		int at = -1;
		for (size_t i = 0; i < track->Sections.size(); i++) {
			const Section& s = track->Sections[i];
			if (m_Frame >= s.Start && (m_Frame < s.End || (s.End >= m_Sequence->Length && m_Frame >= m_Sequence->Length))) at = static_cast<int>(i);
		}
		if (at < 0) return {};
		const Section& s = track->Sections[static_cast<size_t>(at)];
		CameraCut cut;
		cut.Camera = usable(EntityOf(scene, s.Camera));
		if (!cut) return {};
		if (s.BlendIn > 0.0f && m_Frame < s.Start + s.BlendIn) {
			const Section* before = at > 0 ? &track->Sections[static_cast<size_t>(at - 1)] : nullptr;
			cut.From = before && before->End >= s.Start - kNear ? usable(EntityOf(scene, before->Camera)) : game();
			if (cut.From && cut.From != cut.Camera) { cut.Blend = Smooth((m_Frame - s.Start) / s.BlendIn); return cut; }
			cut.From = {};
		}
		const bool next = static_cast<size_t>(at + 1) < track->Sections.size() && track->Sections[static_cast<size_t>(at + 1)].Start <= s.End + kNear;
		if (s.BlendOut > 0.0f && !next && m_Frame > s.End - s.BlendOut) {
			if (const Entity back = game(); back && back != cut.Camera) {
				cut.From = cut.Camera;
				cut.Camera = back;
				cut.Blend = Smooth((m_Frame - (s.End - s.BlendOut)) / s.BlendOut);
			}
		}
		return cut;
	}

	void SequencePlayer::ApplyCamera(Scene& scene) {
		if (m_Preview) return;
		CameraCut cut = Cut(scene);
		if (!cut) {
			if (!m_HasCamera) return;
			if (Entity game = ByID(scene, m_GameCamera)) scene.SetPrimaryCamera(game);   // a gap between shots
			m_HasCamera = false;
			return;
		}
		if (!m_HasCamera) {
			Entity game = scene.GetPrimaryCameraEntity();
			m_GameCamera = game ? static_cast<uint64_t>(game.GetUUID()) : 0;
			m_HasCamera = true;
		}
		if (!cut.From || cut.Blend >= 1.0f) {
			if (!cut.Camera.GetComponent<CameraComponent>().Primary || scene.GetPrimaryCameraEntity() != cut.Camera) scene.SetPrimaryCamera(cut.Camera);
			return;
		}
		// Between two cameras: one of its own
		Entity blend = ByID(scene, m_BlendCamera);
		if (!blend) {
			blend = scene.CreateEntity("Sequence Camera");
			blend.AddComponent<CameraComponent>().Primary = false;
			m_BlendCamera = static_cast<uint64_t>(blend.GetUUID());
		}
		const CameraShot shot = CameraShot::Mix(CameraShot::Of(scene, cut.From), CameraShot::Of(scene, cut.Camera), cut.Blend);
		auto& transform = blend.GetComponent<TransformComponent>();
		transform.Translation = shot.Position;
		transform.Rotation = glm::eulerAngles(shot.Rotation);
		auto& lens = blend.GetComponent<CameraComponent>();
		lens.Camera = cut.Camera.GetComponent<CameraComponent>().Camera;   // its planes and shape
		lens.Camera.SetPerspectiveVerticalFOV(shot.FieldOfView);
		lens.DepthOfField = shot.DepthOfField;
		lens.FocusDistance = shot.FocusDistance;
		lens.FStop = shot.FStop;
		if (scene.GetPrimaryCameraEntity() != blend) scene.SetPrimaryCamera(blend);
	}

}
