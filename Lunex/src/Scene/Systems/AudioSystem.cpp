#include "stpch.h"
#include "AudioSystem.h"

#include "Audio/AudioEngine.h"
#include "Audio/AudioMusic.h"
#include "Audio/AudioWwise.h"
#include "Physics/PhysicsCore.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace Lunex {

	namespace {
		glm::vec3 Normalized(const glm::vec3& v, const glm::vec3& fallback) {
			const float l = glm::length(v);
			return l > 1e-5f ? v / l : fallback;
		}

		AudioPlayParams ParamsOf(Scene& scene, Entity entity, const AudioSourceComponent& c) {
			AudioPlayParams p;
			const glm::mat4 world = scene.GetWorldTransform(entity);
			p.Entity = static_cast<uint64_t>(entity.GetUUID());
			p.Position = glm::vec3(world[3]);
			p.Direction = Normalized(-glm::vec3(world[2]), glm::vec3(0.0f, 0.0f, -1.0f));
			p.Volume = c.Mute ? 0.0f : c.Volume;
			p.Pitch = c.Pitch;
			if (c.Override) {
				p.Loop = c.Loop;
				p.Bus = c.Bus;
				p.Spatial = AudioSystem::SpatialOf(c);
			}
			return p;
		}

		// What only a new voice can change
		std::string SetupOf(const AudioSourceComponent& c) {
			std::string setup = c.Source + (c.PlayOnStart ? "|start" : "|");
			if (c.Override) setup += "|" + c.Bus + (c.Loop ? "|loop" : "|") + (c.Spatial ? "|3d" : "|") + (c.Occlusion ? "|occluded" : "|");
			return setup;
		}
	}

	namespace {
		// The .luaudio of a source. Null: a plain file, an event of Wwise or nothing
		Ref<AudioAsset> AssetOf(const std::string& source) {
			if (source.empty()) return nullptr;
			std::filesystem::path file = AudioAsset::Resolve(source);
			if (!file.has_extension()) file = AudioEngine::FindEvent(source);
			return file.extension() == ".luaudio" ? AudioAsset::GetOrLoad(file) : nullptr;
		}
	}

	void AudioSystem::SetSpatial(AudioSourceComponent& c, const AudioSpatial& s) {
		c.Spatial = s.Enabled;
		c.Rolloff = static_cast<int>(s.Rolloff);
		c.MinDistance = s.MinDistance;
		c.MaxDistance = s.MaxDistance;
		c.RolloffFactor = s.RolloffFactor;
		c.Doppler = s.Doppler;
		c.ConeInner = s.ConeInner;
		c.ConeOuter = s.ConeOuter;
		c.ConeOuterGain = s.ConeOuterGain;
		c.Occlusion = s.Occlusion;
	}

	void AudioSystem::TakeOwnSettings(AudioSourceComponent& c) {
		if (c.Override) return;
		if (const Ref<AudioAsset> asset = AssetOf(c.Source)) {
			SetSpatial(c, asset->Spatial);
			c.Bus = asset->Bus;
			c.Loop = asset->Loop;
		}
		c.Override = true;
	}

	AudioSpatial AudioSystem::SpatialOf(const AudioSourceComponent& c) {
		if (!c.Override) {
			const Ref<AudioAsset> asset = AssetOf(c.Source);
			return asset ? asset->Spatial : AudioSpatial{};
		}
		AudioSpatial s;
		s.Enabled = c.Spatial;
		s.Rolloff = static_cast<AudioRolloff>(c.Rolloff);
		s.MinDistance = c.MinDistance;
		s.MaxDistance = c.MaxDistance;
		s.RolloffFactor = c.RolloffFactor;
		s.Doppler = c.Doppler;
		s.ConeInner = c.ConeInner;
		s.ConeOuter = c.ConeOuter;
		s.ConeOuterGain = c.ConeOuterGain;
		s.Occlusion = c.Occlusion;
		return s;
	}

	uint64_t AudioSystem::Play(Entity entity) {
		if (!entity || !entity.HasComponent<AudioSourceComponent>()) return 0;
		auto& c = entity.GetComponent<AudioSourceComponent>();
		if (c.Voice.ID) AudioEngine::Stop(c.Voice.ID, 0.02f);
		c.Voice.ID = AudioEngine::Play(c.Source, ParamsOf(*entity.GetScene(), entity, c));
		c.Started = true;
		return c.Voice.ID;
	}

	void AudioSystem::Stop(Entity entity, float fade) {
		if (!entity || !entity.HasComponent<AudioSourceComponent>()) return;
		auto& c = entity.GetComponent<AudioSourceComponent>();
		if (c.Voice.ID) AudioEngine::Stop(c.Voice.ID, fade);
		c.Voice.ID = 0;
	}

	void AudioSystem::OnDetach() {
		EndAudition();
		if (m_Running) OnRuntimeStop();
		m_Context = nullptr;
	}

	// The mixer of the project, before a script sets the volume of a bus
	void AudioSystem::OnRuntimePrepare(SceneMode mode) { if (IsActiveInMode(mode)) AudioEngine::GetMixer(); }

	void AudioSystem::OnRuntimeStart(SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		m_Running = true;
		Begin();
	}

	void AudioSystem::Begin() {
		m_Tracked.clear();
		m_ZoneBuses.clear();
		m_MusicSetup.clear();
		m_ListenerHasLast = false;
		m_MusicOwner = entt::null;
		for (auto e : m_Context->Registry->view<MusicComponent>()) m_Context->Registry->get<MusicComponent>(e).Started = false;
		auto view = m_Context->Registry->view<AudioSourceComponent>();
		if (view.begin() == view.end()) return;   // silent scenes do not need the device yet
		AudioEngine::StopPreviews();
		// Decode what will be needed before the first frame that plays it
		for (auto e : view) {
			auto& c = view.get<AudioSourceComponent>(e);
			c.Started = false;
			c.Voice.ID = 0;
		}
	}

	void AudioSystem::OnRuntimeStop() {
		if (!m_Running) return;
		m_Running = false;
		AudioEngine::SetGameRunning(false);
		AudioEngine::SetOcclusionTest(nullptr);
		AudioEngine::SetSnapshot("", 0.0f);
		for (const std::string& bus : AudioEngine::GetBusNames()) AudioEngine::SetZoneReverb(bus, 0.0f, 0.6f, 0.5f);
		AudioEngine::StopAll();
		AudioEngine::ResetGameState();
		m_Tracked.clear();
		m_MusicOwner = entt::null;
		if (m_Context && m_Context->Registry) {
			auto view = m_Context->Registry->view<AudioSourceComponent>();
			for (auto e : view) { view.get<AudioSourceComponent>(e).Voice.ID = 0; view.get<AudioSourceComponent>(e).Started = false; }
		}
	}

	void AudioSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Running || !IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		if (mode == SceneMode::Paused) { AudioEngine::SetGamePaused(true); return; }   // editor pause: voices hold
		Scene* scene = m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		const float dt = std::max(static_cast<float>(ts), 1e-4f);
		AudioEngine::SetGameRunning(true);
		AudioEngine::SetGamePaused(Scene::GetTimeScale() <= 0.0f);
		AudioEngine::SetOcclusionTest([](const glm::vec3& from, const glm::vec3& to) {
			PhysicsWorld* world = PhysicsCore::Get().GetWorld();
			if (!world) return 0.0f;
			const auto hit = world->Raycast(from, to);
			return hit.Hit && glm::length(hit.HitPoint - to) > 0.75f ? 1.0f : 0.0f;   // not its own collider
		});

		// ---- Listener: its component, else the primary camera ----
		entt::entity listener = entt::null;
		for (auto e : registry.view<AudioListenerComponent, TransformComponent>())
			if (registry.get<AudioListenerComponent>(e).Active) { listener = e; break; }
		if (listener == entt::null)
			for (auto e : registry.view<CameraComponent, TransformComponent>())
				if (registry.get<CameraComponent>(e).Primary) { listener = e; break; }
		glm::vec3 ear(0.0f);
		if (listener != entt::null) ear = Listen(scene->GetWorldTransform(Entity{ listener, scene }), dt);

		UpdateSources(dt);
		UpdateMusic();
		UpdateZones(ear);
	}

	void AudioSystem::Audition(const glm::mat4& listener, float dt) {
		if (m_Running || !m_Context || !m_Context->Registry) return;
		if (!m_Auditioning) {
			m_Auditioning = true;
			AudioEngine::GetMixer();
			Begin();
		}
		dt = std::max(dt, 1e-4f);
		AudioEngine::SetGameRunning(true);
		AudioEngine::SetGamePaused(false);
		const glm::vec3 ear = Listen(listener, dt);
		RestartChanged();
		UpdateSources(dt);
		UpdateMusic();
		UpdateZones(ear);
	}

	void AudioSystem::EndAudition() {
		if (!m_Auditioning) return;
		m_Auditioning = false;
		AudioEngine::SetGameRunning(false);
		for (const std::string& bus : AudioEngine::GetBusNames()) AudioEngine::SetZoneReverb(bus, 0.0f, 0.6f, 0.5f);
		AudioEngine::StopAll();
		m_Tracked.clear();
		m_MusicOwner = entt::null;
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<AudioSourceComponent>()) {
			auto& c = m_Context->Registry->get<AudioSourceComponent>(e);
			c.Voice.ID = 0;
			c.Started = false;
		}
	}

	// While it is edited: another sound, bus or loop starts the source again, and so does an undo that brought it back
	void AudioSystem::RestartChanged() {
		for (auto e : m_Context->Registry->view<AudioSourceComponent, TransformComponent>()) {
			auto& c = m_Context->Registry->get<AudioSourceComponent>(e);
			Tracked& t = m_Tracked[e];
			std::string setup = SetupOf(c);
			if (t.Setup == setup && (!t.Voice || t.Voice == c.Voice.ID)) continue;
			if (t.Voice) AudioEngine::Stop(t.Voice, 0.05f);
			t = {};
			t.Setup = std::move(setup);
			c.Voice.ID = 0;
			c.Started = false;
		}
		std::string music;
		auto view = m_Context->Registry->view<MusicComponent>();
		for (auto e : view)
			if (const auto& m = view.get<MusicComponent>(e); m.PlayOnStart && !m.Music.empty()) music += m.Music + "|" + m.Section + "|";
		if (music == m_MusicSetup) return;
		if (!m_MusicSetup.empty()) AudioMusic::Stop(0.2f);
		m_MusicSetup = std::move(music);
		m_MusicOwner = entt::null;
		for (auto e : view) view.get<MusicComponent>(e).Started = false;
	}

	glm::vec3 AudioSystem::Listen(const glm::mat4& world, float dt) {
		const glm::vec3 ear = glm::vec3(world[3]);
		glm::vec3 velocity = m_ListenerHasLast ? (ear - m_ListenerLast) / dt : glm::vec3(0.0f);
		if (glm::length(velocity) > 150.0f) velocity = glm::vec3(0.0f);   // teleported
		m_ListenerLast = ear;
		m_ListenerHasLast = true;
		AudioEngine::SetListener(ear, Normalized(-glm::vec3(world[2]), glm::vec3(0.0f, 0.0f, -1.0f)), Normalized(glm::vec3(world[1]), glm::vec3(0.0f, 1.0f, 0.0f)), velocity);
		return ear;
	}

	void AudioSystem::UpdateSources(float dt) {
		Scene* scene = m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<AudioSourceComponent, TransformComponent>()) {
			Entity entity{ e, scene };
			auto& c = registry.get<AudioSourceComponent>(e);
			if (!c.Started) {
				c.Started = true;
				if (c.PlayOnStart && !c.Source.empty()) Play(entity);
			}
			if (!c.Voice.ID) continue;
			if (!AudioEngine::IsPlaying(c.Voice.ID)) { c.Voice.ID = 0; m_Tracked[e].Voice = 0; m_Tracked[e].HasLast = false; continue; }
			const AudioPlayParams p = ParamsOf(*scene, entity, c);
			Tracked& t = m_Tracked[e];
			glm::vec3 velocity = t.HasLast ? (p.Position - t.Last) / dt : glm::vec3(0.0f);
			if (glm::length(velocity) > 150.0f) velocity = glm::vec3(0.0f);
			t.Voice = c.Voice.ID;
			t.Last = p.Position;
			t.HasLast = true;
			if (p.Spatial) AudioEngine::SetSpatial(c.Voice.ID, *p.Spatial);
			AudioEngine::SetTransform(c.Voice.ID, p.Position, p.Direction, velocity);
			AudioEngine::SetVolume(c.Voice.ID, p.Volume);
			AudioEngine::SetPitch(c.Voice.ID, p.Pitch);
			if (Wwise::IsRunning()) Wwise::SetEntityTransform(p.Entity, p.Position, p.Direction, glm::vec3(0.0f, 1.0f, 0.0f));
		}
		// Destroyed entities / removed components
		for (auto it = m_Tracked.begin(); it != m_Tracked.end();) {
			if (registry.valid(it->first) && registry.all_of<AudioSourceComponent>(it->first)) { ++it; continue; }
			if (it->second.Voice) AudioEngine::Stop(it->second.Voice, 0.05f);
			it = m_Tracked.erase(it);
		}
	}

	void AudioSystem::UpdateMusic() {
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<MusicComponent>()) {
			auto& m = registry.get<MusicComponent>(e);
			if (m.Started) continue;
			m.Started = true;
			if (m.PlayOnStart && !m.Music.empty() && AudioMusic::Play(AudioAsset::Resolve(m.Music), m.FadeIn, m.Section)) m_MusicOwner = e;
		}
		if (m_MusicOwner != entt::null && !(registry.valid(m_MusicOwner) && registry.all_of<MusicComponent>(m_MusicOwner))) {
			// Destroyed: its music stops only when it asked to (the component is gone, so is the setting: kept here)
			if (m_MusicStopOnDestroy) AudioMusic::Stop(m_MusicFadeOut);
			m_MusicOwner = entt::null;
		}
		else if (m_MusicOwner != entt::null) {
			const auto& m = registry.get<MusicComponent>(m_MusicOwner);
			m_MusicStopOnDestroy = m.StopOnDestroy;
			m_MusicFadeOut = m.FadeOut;
		}
	}

	// The strongest one per bus
	void AudioSystem::UpdateZones(const glm::vec3& ear) {
		Scene* scene = m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		std::unordered_map<std::string, AudioReverbZoneComponent> zones;
		for (auto e : registry.view<AudioReverbZoneComponent, TransformComponent>()) {
			AudioReverbZoneComponent z = registry.get<AudioReverbZoneComponent>(e);
			const float d = glm::length(ear - glm::vec3(scene->GetWorldTransform(Entity{ e, scene })[3]));
			z.Wet *= std::clamp((z.Radius + z.Falloff - d) / std::max(z.Falloff, 0.01f), 0.0f, 1.0f);
			auto [it, fresh] = zones.try_emplace(z.Bus, z);
			if (!fresh && z.Wet > it->second.Wet) it->second = z;
		}
		for (const std::string& bus : m_ZoneBuses) if (!zones.count(bus)) AudioEngine::SetZoneReverb(bus, 0.0f, 0.6f, 0.5f);   // its zone is gone
		m_ZoneBuses.clear();
		for (const auto& [bus, z] : zones) {
			AudioEngine::SetZoneReverb(bus, z.Wet, z.Room, z.Damp);
			m_ZoneBuses.push_back(bus);
		}
	}

}
