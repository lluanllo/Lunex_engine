#pragma once

#include "Core/Core.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	/**
	 * @class PerceptionSystem
	 * @brief What the entities with a Perception component see and hear, in Play mode, before the
	 * behavior trees. Each one remembers what it perceived for a while, and its scripts and blueprint
	 * hear about it (On Perceived when it starts, On Forgotten when it is not remembered any more).
	 */
	class PerceptionSystem : public ISceneSystem {
	public:
		struct Known {
			Entity Target;
			bool Seen = false;           // now
			bool Heard = false;          // a noise not long ago
			bool BySight = false;        // the last time it was perceived, it was seen
			glm::vec3 LastPosition{ 0.0f };
			float LastSensed = 0.0f;     // time of the scene
			float Age = 0.0f;            // seconds since it was perceived
		};

		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Script) - 4); }

		static PerceptionSystem* Of(Scene& scene);
		// A noise: heard by those within their Hearing Range times `loudness`. `who` made it
		void MakeNoise(const glm::vec3& at, float loudness, Entity who);
		// What an entity perceives now or remembers, the most recent first
		std::vector<Known> GetKnown(Entity self);
		void Forget(Entity self, Entity target = {});   // empty target: all
		// How many perceive `target` now, or remember it
		int CountAware(Entity target) const;

	private:
		struct Noise { glm::vec3 At; float Loudness; Entity Who; };
		struct Perceiver { float Timer = 0.0f; std::vector<Known> Known; };
		void Look(Entity self, Perceiver& p, float now);

		std::unordered_map<entt::entity, Perceiver> m_Perceivers;
		std::vector<Noise> m_Noises;
		float m_Time = 0.0f;
		bool m_Running = false;
		static inline std::string s_Name = "PerceptionSystem";
	};

}
