#pragma once

/**
 * @file GameSession.h
 * @brief The running game: its scene and what the game asks for between frames
 * (another scene, a saved game, quitting). The editor's SceneSession in Play, without
 * an edited scene behind it.
 */

#include "Core/Core.h"
#include "Core/Timestep.h"

#include <filesystem>
#include <string>

namespace Lunex {

	class Scene;

	class GameSession {
	public:
		// The scene path is relative to the project's assets
		bool Start(const std::string& scene);
		void Stop();

		void Update(Timestep ts);
		// After the frame: scene changes, saves, loads. False when the game quit
		bool ProcessRequests();

		void SetViewportSize(uint32_t width, uint32_t height);
		Ref<Scene> Active() const { return m_Active; }

	private:
		std::filesystem::path ResolveScenePath(const std::string& path) const;
		Ref<Scene> LoadScene(const std::string& path) const;
		void Swap(const Ref<Scene>& next, const std::string& loadedSlot = {});

		Ref<Scene> m_Active;
		std::string m_StartScene;
		uint32_t m_Width = 0, m_Height = 0;
	};

}
