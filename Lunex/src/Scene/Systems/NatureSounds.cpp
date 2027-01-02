#include "stpch.h"
#include "NatureSounds.h"

#include "Audio/AudioEngine.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/WaterSystem.h"
#include "Simulation/SimTypes.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr size_t kMostFires = 12;        // heard at once: the loudest from where the listener is
		constexpr float kSpeedOfSound = 343.0f;

		AudioPlayParams At(const glm::vec3& at, float volume, float pitch, float nearest, float farthest) {
			AudioPlayParams p;
			p.Position = at;
			p.Volume = volume;
			p.Pitch = pitch;
			AudioSpatial place;
			place.Enabled = true;
			place.MinDistance = nearest;
			place.MaxDistance = farthest;
			place.Occlusion = true;
			p.Spatial = place;
			return p;
		}
		AudioVoice Play(const char* sound, const AudioPlayParams& params) { return AudioEngine::Play(AudioAsset::GetOrLoad(sound), params); }
	}

	void NatureSounds::Clear() {
		m_Fires.clear();
		m_Waters.clear();
		m_Bangs.clear();
	}

	void NatureSounds::Update(Scene& scene, const glm::vec3& ear, float dt) {
		Fires(scene, ear, dt);
		Waters(scene, ear, dt);
		Bangs(dt);
	}

	void NatureSounds::Follow(Loop& loop, const char* sound, const glm::vec3& at, float loud, float pitch, float nearest, float farthest, const glm::vec3& ear, float dt) {
		// (it takes a moment to catch and a little more to die)
		loop.Loud += (loud - loop.Loud) * (1.0f - std::exp(-dt / (loud > loop.Loud ? 0.25f : 0.7f)));
		loop.At = loop.Placed ? glm::mix(at, loop.At, std::exp(-dt / 0.15f)) : at;
		loop.Placed = true;
		// (with some room, so that it does not start and stop at the edge)
		const float reach = farthest * (loop.Voice ? 1.1f : 1.0f);
		const bool heard = loop.Loud > (loop.Voice ? 0.004f : 0.01f) && glm::distance(loop.At, ear) < reach;
		if (loop.Voice && (!heard || !AudioEngine::IsPlaying(loop.Voice))) {
			AudioEngine::Stop(loop.Voice, 0.1f);
			loop.Voice = 0;
			return;
		}
		if (!heard) return;
		if (!loop.Voice) {
			AudioPlayParams p = At(loop.At, loop.Loud, pitch, nearest, farthest);
			p.Loop = true;
			p.FadeIn = 0.1f;
			loop.Voice = Play(sound, p);
			return;
		}
		AudioEngine::SetVolume(loop.Voice, loop.Loud);
		AudioEngine::SetPitch(loop.Voice, pitch);
		AudioEngine::SetTransform(loop.Voice, loop.At, { 0.0f, 0.0f, -1.0f }, glm::vec3(0.0f));
	}

	void NatureSounds::Fires(Scene& scene, const glm::vec3& ear, float dt) {
		auto view = scene.GetAllEntitiesWith<GasSourceComponent, TransformComponent>();
		std::vector<glm::mat4> domains;
		for (auto e : scene.GetAllEntitiesWith<GasDomainComponent, TransformComponent>())
			if (!scene.IsHidden(e)) domains.push_back(glm::inverse(scene.GetWorldTransform({ e, &scene })));

		struct Burning { entt::entity Of; glm::vec3 At; float Loud, Size, Heard; };
		std::vector<Burning> burning;
		for (auto e : view) {
			const auto& source = view.get<GasSourceComponent>(e);
			if (!(source.Sound > 0.0f) && !m_Fires.count(e)) continue;
			const auto [known, fresh] = m_Fires.try_emplace(e);
			Fire& fire = known->second;
			// (it began again; one that was over before it was listened to makes no bang)
			const double before = fresh && !source.IsFeeding() ? source.Age : source.Age < fire.Age ? 0.0 : fire.Age;
			const bool ran = source.Age > before;
			fire.Age = source.Age;
			const glm::mat4 world = scene.GetWorldTransform({ e, &scene });
			const glm::vec3 at(world[3]);
			// (what feeds no fire makes no noise, nor what is out of every domain)
			const bool burns = source.Fuel * source.Flow > 0.2f && source.Sound > 0.0f && !scene.IsHidden(e) && std::any_of(domains.begin(), domains.end(), [&](const glm::mat4& inside) {
				const glm::vec3 p = glm::abs(glm::vec3(inside * glm::vec4(at, 1.0f)));
				return std::max({ p.x, p.y, p.z }) <= 0.5f;
			});
			const float size = std::max(std::cbrt(glm::length(glm::vec3(world[0])) * glm::length(glm::vec3(world[1])) * glm::length(glm::vec3(world[2]))), 0.05f);
			if (source.IsBlast()) {
				if (burns && ran && source.Enabled && source.StartedSince(before)) {
					// (a blast can have several sources: one bang)
					const auto same = std::find_if(m_Bangs.begin(), m_Bangs.end(), [&](const Bang& b) { return b.Old < 0.2f && glm::distance(b.At, at) < 4.0f + size + b.Size; });
					if (same != m_Bangs.end()) { same->Volume = std::max(same->Volume, source.Sound); same->Size = std::max(same->Size, size); }
					else m_Bangs.push_back({ at, source.Sound, size, glm::distance(at, ear) / kSpeedOfSound });
				}
				continue;
			}
			const float loud = burns && source.IsFeeding() ? source.Sound * std::clamp(0.3f + 0.45f * size, 0.3f, 1.4f) * std::clamp(source.Fuel, 0.3f, 1.2f) : 0.0f;
			if (loud <= 0.0f && !fire.Sound.Voice) continue;
			burning.push_back({ e, at, loud, size, loud / (1.0f + glm::distance(at, ear)) });
		}
		// The ones of a simulation graph: a bang for each shock wave, and one fire for all its emitters
		for (auto e : scene.GetAllEntitiesWith<GasDomainComponent, TransformComponent>()) {
			const auto& domain = Entity{ e, &scene }.GetComponent<GasDomainComponent>();
			if (!domain.State.Graph) continue;
			const auto [known, fresh] = m_Fires.try_emplace(e);
			Fire& fire = known->second;
			if (fresh) fire.Blasts = domain.State.Blasts;
			if (domain.State.Blasts != fire.Blasts) {
				fire.Blasts = domain.State.Blasts;
				if (domain.Sound > 0.0f && !scene.IsHidden(e)) m_Bangs.push_back({ domain.State.BlastAt, domain.Sound, domain.State.BlastSize, glm::distance(domain.State.BlastAt, ear) / kSpeedOfSound });
			}
			const glm::mat4 world = scene.GetWorldTransform({ e, &scene });
			const float scale = glm::length(glm::vec3(world[1]));
			glm::vec3 at(0.0f);
			float fuel = 0.0f, size = 0.0f;
			for (const Sim::Emitter& emitter : domain.State.Graph->Emitters) {
				if (!emitter.Feeds || !domain.Feeds || scene.IsHidden(e) || emitter.Fuel * emitter.Flow <= 0.2f) continue;
				const glm::vec3 wide = emitter.Where->Max - emitter.Where->Min;
				if (emitter.Fuel > fuel) { fuel = emitter.Fuel; at = (emitter.Where->Max + emitter.Where->Min) * 0.5f; size = std::clamp(std::cbrt(wide.x * wide.y * wide.z) * scale, 0.05f, 6.0f); }
			}
			const float loud = fuel > 0.0f ? domain.Sound * std::clamp(0.3f + 0.45f * size, 0.3f, 1.4f) * std::clamp(fuel, 0.3f, 1.2f) : 0.0f;
			if (loud <= 0.0f && !fire.Sound.Voice) continue;
			const glm::vec3 there(world * glm::vec4(at, 1.0f));
			burning.push_back({ e, there, loud, std::max(size, 0.05f), loud / (1.0f + glm::distance(there, ear)) });
		}
		std::sort(burning.begin(), burning.end(), [](const Burning& a, const Burning& b) { return a.Heard > b.Heard; });
		for (size_t i = 0; i < burning.size(); i++) {
			const Burning& b = burning[i];
			// (a large fire is lower, and is heard from further)
			Follow(m_Fires[b.Of].Sound, "Fire.synth", b.At, i < kMostFires ? b.Loud : 0.0f, std::clamp(std::pow(b.Size, -0.18f), 0.65f, 1.35f), 0.8f + b.Size, 18.0f + 14.0f * b.Size, ear, dt);
		}
		for (auto it = m_Fires.begin(); it != m_Fires.end();) {
			if (view.contains(it->first) || (scene.GetAllEntitiesWith<GasDomainComponent>().contains(it->first) && Entity{ it->first, &scene }.GetComponent<GasDomainComponent>().State.Graph)) { ++it; continue; }
			if (it->second.Sound.Voice) AudioEngine::Stop(it->second.Sound.Voice, 0.3f);
			it = m_Fires.erase(it);
		}
	}

	void NatureSounds::Bangs(float dt) {
		for (Bang& b : m_Bangs) {
			b.Old += dt;
			b.Wait -= dt;
			if (b.Heard || b.Wait > 0.0f) continue;
			b.Heard = true;
			Play("Explosion.synth", At(b.At, b.Volume, std::clamp(std::pow(std::max(b.Size, 0.1f), -0.15f), 0.6f, 1.4f), 4.0f + 2.0f * b.Size, 150.0f + 60.0f * b.Size));
		}
		std::erase_if(m_Bangs, [](const Bang& b) { return b.Heard && b.Old > 0.2f; });
	}

	void NatureSounds::Waters(Scene& scene, const glm::vec3& ear, float dt) {
		auto view = scene.GetAllEntitiesWith<WaterComponent>();
		for (auto e : view) {
			const auto& water = Entity{ e, &scene }.GetComponent<WaterComponent>();
			for (const WaterSystem::Dive& dive : WaterSystem::TakeDives(water))
				if (water.Sound > 0.0f && glm::distance(dive.At, ear) < 60.0f) Play("Splash.synth", At(dive.At, water.Sound * dive.Loud, 1.25f - 0.45f * dive.Loud, 1.5f + 2.0f * dive.Loud, 60.0f));
			if (!(water.Sound > 0.0f) && !m_Waters.count(e)) continue;
			WaterSystem::Sounding s = scene.IsHidden(e) || !(water.Sound > 0.0f) ? WaterSystem::Sounding{} : WaterSystem::SoundOf(water, ear);
			Water& w = m_Waters[e];
			if (s.Stream + s.Rush <= 0.0f) { s.At = w.Stream.Placed ? w.Stream.At : ear; if (!w.Stream.Voice && !w.Rush.Voice) continue; }
			Follow(w.Stream, "Stream.synth", s.At, water.Sound * s.Stream * 0.8f, 1.15f - 0.35f * s.Stream, 1.2f, 25.0f, ear, dt);
			Follow(w.Rush, "Rush.synth", s.At, water.Sound * s.Rush, 1.25f - 0.45f * s.Rush, 1.5f + 4.0f * s.Rush, 30.0f + 70.0f * s.Rush, ear, dt);
		}
		for (auto it = m_Waters.begin(); it != m_Waters.end();) {
			if (view.contains(it->first)) { ++it; continue; }
			for (Loop* loop : { &it->second.Stream, &it->second.Rush }) if (loop->Voice) AudioEngine::Stop(loop->Voice, 0.3f);
			it = m_Waters.erase(it);
		}
	}

}
