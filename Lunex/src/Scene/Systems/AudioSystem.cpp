#include "stpch.h"
#include "AudioSystem.h"

#include "Audio/AudioEngine.h"
#include "Audio/AudioMusic.h"
#include "Audio/AudioSpace.h"
#include "Audio/AudioWwise.h"
#include "Physics/BodyOwner.h"
#include "Physics/PhysicsCore.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/FootstepSystem.h"
#include "Scene/Systems/PerceptionSystem.h"
#include "Scene/World/World.h"

#include <algorithm>
#include <map>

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
			SetSpatial(c, AudioEngine::SpatialOf(*asset));
			c.Bus = asset->Bus;
			c.Loop = asset->Loop;
		}
		c.Override = true;
	}

	AudioSpatial AudioSystem::SpatialOf(const AudioSourceComponent& c) {
		if (!c.Override) {
			const Ref<AudioAsset> asset = AssetOf(c.Source);
			return asset ? AudioEngine::SpatialOf(*asset) : AudioSpatial{};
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

	// What is between two points takes away, by the surface of each wall
	static float Walls(Scene* scene, const glm::vec3& from, const glm::vec3& to) {
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		const float length = glm::length(to - from);
		if (!world || length < 0.1f) return 0.0f;
		const glm::vec3 step = (to - from) / length * 0.05f;
		glm::vec3 at = from;
		const void* last = nullptr;
		float taken = 0.0f;
		for (int i = 0; i < 6 && taken < 0.98f; i++) {
			const auto hit = world->Raycast(at, to);
			if (!hit.Hit || glm::length(hit.HitPoint - to) <= 0.75f) break;   // not its own collider
			if (hit.HitBody != last) {   // else the other face of the same wall
				Entity wall{ BodyOwner::Of(hit.HitBody), scene };
				taken = AudioSpace::Behind(taken, AudioSpace::Blocks(wall ? FootstepSystem::SurfaceOf(wall) : std::string()));
			}
			last = hit.HitBody;
			at = hit.HitPoint + step;
			if (glm::length(to - at) < 0.1f) break;
		}
		return taken;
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
		m_Nature.Clear();
		m_ZoneBuses.clear();
		m_Ambiences.clear();
		m_Driven.clear();
		m_MusicSetup.clear();
		for (auto e : m_Context->Registry->view<AudioParameterComponent>()) {
			auto& c = m_Context->Registry->get<AudioParameterComponent>(e);
			c.Raw = c.Value = 0.0f;
			c.Known = false;
		}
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
		ClearPlace();
		AudioEngine::StopAll();
		AudioEngine::ResetGameState();
		m_Tracked.clear();
		m_Nature.Clear();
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
		AudioEngine::SetOcclusionTest([scene](const glm::vec3& from, const glm::vec3& to) { return Walls(scene, from, to); });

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
		m_Nature.Update(*m_Context->OwningScene, ear, dt);
		UpdateParameters(ear, dt);
		UpdateMusic();
		UpdateZones(ear, dt);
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
		m_Nature.Update(*m_Context->OwningScene, ear, dt);
		UpdateParameters(ear, dt);
		UpdateMusic();
		UpdateZones(ear, dt);
	}

	void AudioSystem::EndAudition() {
		if (!m_Auditioning) return;
		m_Auditioning = false;
		AudioEngine::SetGameRunning(false);
		ClearPlace();
		AudioEngine::StopAll();
		m_Tracked.clear();
		m_Nature.Clear();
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

	void AudioSystem::ClearPlace() {
		for (const std::string& bus : AudioEngine::GetBusNames()) AudioEngine::SetZoneReverb(bus, 0.0f, 0.6f, 0.5f);
		for (const std::string& name : m_Driven) AudioEngine::SetParameter(name, 0.0f);
		m_ZoneBuses.clear();
		m_Ambiences.clear();
		m_Driven.clear();
	}

	// The reverb of the strongest one per bus, and the ambiences of all that are heard
	void AudioSystem::UpdateZones(const glm::vec3& ear, float dt) {
		Scene* scene = m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		std::vector<entt::entity> entities;
		std::vector<AudioSpace::Zone> around;
		for (auto e : registry.view<AudioReverbZoneComponent, TransformComponent>()) {
			const auto& z = registry.get<AudioReverbZoneComponent>(e);
			const glm::vec3 local = glm::vec3(glm::inverse(AudioSpace::Frame(scene->GetWorldTransform(Entity{ e, scene }))) * glm::vec4(ear, 1.0f));
			const bool box = z.Form == static_cast<int>(AudioReverbZoneComponent::Shape::Box);
			entities.push_back(e);
			around.push_back({ AudioSpace::Presence(box ? AudioSpace::OutsideBox(local, z.Size) : AudioSpace::OutsideSphere(local, z.Radius), z.Falloff), z.Priority });
		}
		const std::vector<float> weights = AudioSpace::Weights(around);

		std::unordered_map<std::string, AudioReverbZoneComponent> zones;
		for (size_t i = 0; i < entities.size(); i++) {
			AudioReverbZoneComponent z = registry.get<AudioReverbZoneComponent>(entities[i]);
			z.Wet *= weights[i];
			auto [it, fresh] = zones.try_emplace(z.Bus, z);
			if (!fresh && z.Wet > it->second.Wet) it->second = z;

			auto found = m_Ambiences.find(entities[i]);
			if (found != m_Ambiences.end() && found->second.Source != z.Ambience) {   // another sound while it is edited
				if (found->second.Voice) AudioEngine::Stop(found->second.Voice, 0.3f);
				m_Ambiences.erase(found);
				found = m_Ambiences.end();
			}
			if (z.Ambience.empty()) continue;
			if (found == m_Ambiences.end()) {
				if (weights[i] <= 0.001f) continue;
				found = m_Ambiences.emplace(entities[i], Ambience{ 0, z.Ambience, 0.0f }).first;
				AudioPlayParams params;
				params.Entity = static_cast<uint64_t>(Entity{ entities[i], scene }.GetUUID());
				params.Volume = 0.0f;
				params.Loop = true;
				params.Spatial = AudioSpatial{};
				params.Spatial->Enabled = false;
				if (std::filesystem::path(z.Ambience).extension() != AudioAsset::Extension) params.Bus = "Ambience";   // a plain file says no bus
				found->second.Voice = AudioEngine::Play(z.Ambience, params);
			}
			// Appearing inside (the start, a teleport) is not a cut
			Ambience& a = found->second;
			a.Weight = AudioSpace::Follow(a.Weight, weights[i], dt, 1.0f, 1.5f);
			if (a.Voice) AudioEngine::SetVolume(a.Voice, a.Weight * z.AmbienceVolume);
			if (a.Weight <= 0.001f && weights[i] <= 0.001f) {
				if (a.Voice) AudioEngine::Stop(a.Voice, 0.05f);
				m_Ambiences.erase(found);
			}
		}
		// Destroyed, or without the component
		for (auto it = m_Ambiences.begin(); it != m_Ambiences.end();) {
			if (std::find(entities.begin(), entities.end(), it->first) != entities.end()) { ++it; continue; }
			if (it->second.Voice) AudioEngine::Stop(it->second.Voice, 0.5f);
			it = m_Ambiences.erase(it);
		}

		for (const std::string& bus : m_ZoneBuses) if (!zones.count(bus)) AudioEngine::SetZoneReverb(bus, 0.0f, 0.6f, 0.5f);   // its zone is gone
		m_ZoneBuses.clear();
		for (const auto& [bus, z] : zones) {
			AudioEngine::SetZoneReverb(bus, z.Wet, z.Room, z.Damp);
			m_ZoneBuses.push_back(bus);
		}
	}

	void AudioSystem::UpdateParameters(const glm::vec3& ear, float dt) {
		Scene* scene = m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		using From = AudioParameterComponent::Source;
		std::map<std::string, float> global;
		PerceptionSystem* perception = nullptr;
		for (auto e : registry.view<AudioParameterComponent, TransformComponent>()) {
			auto& c = registry.get<AudioParameterComponent>(e);
			if (c.Parameter.empty()) continue;
			Entity entity{ e, scene };
			const glm::vec3 at = glm::vec3(scene->GetWorldTransform(entity)[3]);
			float target = 0.0f;
			switch (c.From) {
				case From::Threat:
					if (!perception) perception = PerceptionSystem::Of(*scene);
					c.Raw = perception ? static_cast<float>(perception->CountAware(entity)) : 0.0f;
					break;
				case From::Distance: c.Raw = glm::length(at - ear); break;
				case From::Speed: {
					const float speed = c.Known ? glm::length(at - c.Last) / dt : 0.0f;
					if (speed < 150.0f) c.Raw += (speed - c.Raw) * (1.0f - std::exp(-dt * 10.0f));   // else teleported
					break;
				}
				case From::Hour: c.Raw = World::Get().GetTimeOfDay(); break;
			}
			c.Last = at;
			c.Known = true;
			target = c.From == From::Hour ? AudioSpace::Hours(c.Raw, c.Zero, c.One) : AudioSpace::Map(c.Raw, c.Zero, c.One);
			if (m_Auditioning && c.Test >= 0.0f) target = c.Test;
			c.Value = AudioSpace::Follow(c.Value, target, dt, c.Rise, c.Fall);
			if (!c.Global) { AudioEngine::SetParameter(c.Parameter, c.Value, static_cast<uint64_t>(entity.GetUUID())); continue; }
			auto [it, fresh] = global.try_emplace(c.Parameter, c.Value);
			if (!fresh) it->second = std::max(it->second, c.Value);
		}
		for (const std::string& name : m_Driven) if (!global.count(name)) AudioEngine::SetParameter(name, 0.0f);
		m_Driven.clear();
		for (const auto& [name, value] : global) {
			AudioEngine::SetParameter(name, value);
			m_Driven.push_back(name);
		}
	}

}
