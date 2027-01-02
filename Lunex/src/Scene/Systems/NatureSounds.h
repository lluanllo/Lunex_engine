#pragma once

/**
 * @file NatureSounds.h
 * @brief What is heard of the fire, the blasts and the water of a scene, without sources or files: AudioSystem's.
 * Each one is heard from the place of it that is loudest for the listener, with a sound that the engine makes
 * (Audio/SynthSounds.h) and as loud as what it does.
 */

#include <entt.hpp>
#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;

	class NatureSounds {
	public:
		void Update(Scene& scene, const glm::vec3& ear, float dt);
		void Clear();   // (whoever calls it stops the voices)

	private:
		struct Loop {
			uint64_t Voice = 0;
			glm::vec3 At{ 0.0f };
			float Loud = 0.0f;
			bool Placed = false;
		};
		struct Fire { Loop Sound; double Age = 0.0; uint32_t Blasts = 0; };
		struct Water { Loop Stream, Rush; };
		// A bang on its way: sound takes its time
		struct Bang { glm::vec3 At{ 0.0f }; float Volume = 1.0f, Size = 1.0f, Wait = 0.0f, Old = 0.0f; bool Heard = false; };

		void Fires(Scene& scene, const glm::vec3& ear, float dt);
		void Waters(Scene& scene, const glm::vec3& ear, float dt);
		void Bangs(float dt);
		// Follows a place and a loudness; starts when there is something to hear and ends when there is not
		static void Follow(Loop& loop, const char* sound, const glm::vec3& at, float loud, float pitch, float nearest, float farthest, const glm::vec3& ear, float dt);

		std::unordered_map<entt::entity, Fire> m_Fires;
		std::unordered_map<entt::entity, Water> m_Waters;
		std::vector<Bang> m_Bangs;
	};

}
