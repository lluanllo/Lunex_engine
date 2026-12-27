#pragma once

/**
 * @file GameSession.h
 * @brief The running game: its scene and what the game asks for between frames
 * (another scene, a saved game, quitting). The editor's SceneSession in Play, without
 * an edited scene behind it.
 */

#include "Core/Core.h"
#include "Core/Timestep.h"
#include "Scene/SceneChange.h"

#include <filesystem>
#include <string>

namespace Lunex {

	class Scene;

	class GameSession {
	public:
		// The scene path is relative to the project's assets. The first scene comes behind the loading screen:
		// Active() is null until then. False: there is no such scene
		bool Start(const std::string& scene);
		void Stop();

		void Update(Timestep ts);
		// After the frame: scene changes, saves, loads. False when the game quit
		bool ProcessRequests();

		void SetViewportSize(uint32_t width, uint32_t height);
		Ref<Scene> Active() const { return m_Active; }
		SceneChange& Loading() { return m_Change; }

	private:
		// To the scene, made ready before or not. False: there is no such scene
		bool ChangeScene(const std::string& path, const std::string& loadedSlot = {});
		// Behind the loading screen, or at once
		bool GoTo(const std::string& path, const std::string& loadedSlot = {});

		Ref<Scene> m_Active;
		SceneChange m_Change;
		float m_FrameSeconds = 0.0f;
		std::string m_StartScene;
		uint32_t m_Width = 0, m_Height = 0;
	};

}
