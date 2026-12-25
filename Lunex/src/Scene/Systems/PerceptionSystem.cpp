#include "stpch.h"
#include "PerceptionSystem.h"

#include "AI/Steering.h"
#include "Gameplay/GameEvents.h"
#include "Gameplay/GameplayTags.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <sstream>

namespace Lunex {

	namespace {
		std::vector<std::string> SplitTags(const std::string& text) {
			std::vector<std::string> out;
			std::stringstream in(text);
			std::string part;
			while (std::getline(in, part, ',')) if (std::string tag = GameplayTags::Clean(part); !tag.empty()) out.push_back(tag);
			return out;
		}

		bool Detects(const std::vector<std::string>& tags, Entity e) {
			for (const std::string& tag : tags) if (GameplayTags::Has(e, tag)) return true;
			return false;
		}

		void Tell(Scene& scene, Entity self, GameEvent::Kind what, const PerceptionSystem::Known& k, const char* sense) {
			GameEvent event;
			event.What = what;
			event.Name = sense;
			event.Other = k.Target;
			event.Point = k.LastPosition;
			GameEvents::Send(scene, self, event);
		}
	}

	PerceptionSystem* PerceptionSystem::Of(Scene& scene) { return scene.GetSystem<PerceptionSystem>(); }

	void PerceptionSystem::OnRuntimeStart(SceneMode mode) {
		m_Running = mode == SceneMode::Play;
		m_Time = 0.0f;
		m_Perceivers.clear();
		m_Noises.clear();
	}

	void PerceptionSystem::OnRuntimeStop() {
		m_Running = false;
		m_Perceivers.clear();
		m_Noises.clear();
	}

	void PerceptionSystem::MakeNoise(const glm::vec3& at, float loudness, Entity who) {
		if (m_Running) m_Noises.push_back({ at, std::max(loudness, 0.0f), who });
	}

	void PerceptionSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (mode != SceneMode::Play || !m_Running) return;
		const float dt = static_cast<float>(ts);
		m_Time += dt;
		Scene& scene = *m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		for (auto it = m_Perceivers.begin(); it != m_Perceivers.end();)
			it = !registry.valid(it->first) || !registry.all_of<PerceptionComponent>(it->first) ? m_Perceivers.erase(it) : std::next(it);

		const std::vector<Noise> noises = std::move(m_Noises);
		m_Noises.clear();
		for (auto id : registry.view<PerceptionComponent>()) {
			Entity self{ id, &scene };
			Perceiver& p = m_Perceivers[id];
			const auto& c = self.GetComponent<PerceptionComponent>();
			// Noises, at once
			if (c.HearingRange > 0.0f && !noises.empty()) {
				const std::vector<std::string> tags = SplitTags(c.Detects);
				const glm::vec3 at = AI::Steering::PositionOf(scene, self);
				for (const Noise& n : noises) {
					if (!n.Who || n.Who == self || !scene.IsEntityValid(n.Who) || !Detects(tags, n.Who)) continue;
					if (glm::length(n.At - at) > c.HearingRange * n.Loudness) continue;
					auto known = std::find_if(p.Known.begin(), p.Known.end(), [&](const Known& k) { return k.Target == n.Who; });
					const bool fresh = known == p.Known.end();
					if (fresh) { p.Known.push_back({}); known = std::prev(p.Known.end()); known->Target = n.Who; }
					known->Heard = true;
					known->BySight = false;
					known->LastPosition = n.At;
					known->LastSensed = m_Time;
					if (fresh) Tell(scene, self, GameEvent::Kind::Perceived, *known, "Hearing");
				}
			}
			p.Timer -= dt;
			if (p.Timer <= 0.0f) {
				p.Timer = std::max(c.Every, 0.0f);
				Look(self, p, m_Time);
			}
			// What it does not perceive any more is forgotten after a while
			for (auto k = p.Known.begin(); k != p.Known.end();) {
				const bool gone = !k->Target || !scene.IsEntityValid(k->Target);
				if (k->Heard && m_Time - k->LastSensed > 0.5f) k->Heard = false;
				k->Age = m_Time - k->LastSensed;
				if (gone || (!k->Seen && k->Age > c.Memory)) {
					const Known forgotten = *k;
					k = p.Known.erase(k);
					if (!gone) Tell(scene, self, GameEvent::Kind::Forgotten, forgotten, forgotten.BySight ? "Sight" : "Hearing");
				}
				else ++k;
			}
		}
	}

	void PerceptionSystem::Look(Entity self, Perceiver& p, float now) {
		Scene& scene = *self.GetScene();
		const auto& c = self.GetComponent<PerceptionComponent>();
		for (Known& k : p.Known) k.Seen = false;
		if (c.SightRange <= 0.0f) return;
		AI::Steering::Sight sight;
		sight.Eyes = c.Eyes;
		sight.Range = c.SightRange;
		sight.Angle = c.SightAngle;
		sight.Blockers = c.Blockers;
		for (const std::string& tag : SplitTags(c.Detects))
			for (Entity target : GameplayTags::Find(scene, tag)) {
				if (target == self || !AI::Steering::Sees(scene, self, target, sight)) continue;
				auto known = std::find_if(p.Known.begin(), p.Known.end(), [&](const Known& k) { return k.Target == target; });
				const bool fresh = known == p.Known.end();
				if (fresh) { p.Known.push_back({}); known = std::prev(p.Known.end()); known->Target = target; }
				if (known->Seen) continue;   // (with two of its tags)
				known->Seen = true;
				known->BySight = true;
				known->LastPosition = AI::Steering::PositionOf(scene, target);
				known->LastSensed = now;
				if (fresh) Tell(scene, self, GameEvent::Kind::Perceived, *known, "Sight");
			}
	}

	std::vector<PerceptionSystem::Known> PerceptionSystem::GetKnown(Entity self) {
		auto it = m_Perceivers.find(self);
		if (it == m_Perceivers.end()) return {};
		std::vector<Known> out = it->second.Known;
		std::sort(out.begin(), out.end(), [](const Known& a, const Known& b) { return a.LastSensed > b.LastSensed; });
		return out;
	}

	int PerceptionSystem::CountAware(Entity target) const {
		int count = 0;
		for (const auto& [self, perceiver] : m_Perceivers)
			count += std::any_of(perceiver.Known.begin(), perceiver.Known.end(), [&](const Known& k) { return k.Target == target; });
		return count;
	}

	void PerceptionSystem::Forget(Entity self, Entity target) {
		auto it = m_Perceivers.find(self);
		if (it == m_Perceivers.end()) return;
		auto& known = it->second.Known;
		known.erase(std::remove_if(known.begin(), known.end(), [&](const Known& k) { return !target || k.Target == target; }), known.end());
	}

}
