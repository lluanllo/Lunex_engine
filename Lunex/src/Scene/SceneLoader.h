#pragma once

/**
 * @file SceneLoader.h
 * @brief The next scene, made ready while this one plays.
 *
 * A game asks for it with PreloadScene and changes with LoadScene as always: whoever changes the
 * scene (GameSession, the editor's SceneSession) takes it from here, ready, half ready (the rest is
 * done at once) or never asked for (all of it at once).
 *
 * The file and the models are read on the IO workers. What needs the GPU or the scene is done on the
 * main thread, a little per frame. The new scene does not start, and does not touch the World, the
 * shadows or the physics of the one that plays, until it is taken.
 */

#include "Core/Core.h"

#include <filesystem>
#include <string>

namespace Lunex {

	class Scene;
	class SceneReader;

	struct LoadedScene {
		Ref<Scene> World;              // null: there is no such scene, or it could not be read
		Ref<SceneReader> Reader;

		explicit operator bool() const { return World != nullptr; }
		// The sky and the shadows of its file. They are one for the engine: once the old scene stopped
		void ApplySettings() const;
	};

	class SceneLoader {
	public:
		static SceneLoader& Get();

		// Any moment of the frame (scripts): it begins at the next Update. Relative to the project's assets.
		// Another path replaces the one before; empty: none
		void Request(const std::string& path);
		// 0..1 (1: ready), -1 when nothing was asked for or it failed
		float GetProgress() const;
		// The same, with what it is doing, for a loading screen
		struct Status { std::string What, Detail; float Progress = -1.0f; };
		Status GetStatus() const;
		bool Exists(const std::string& path) const;
		// That one, as its file is now: taking it costs nothing more
		bool IsReady(const std::string& path) const;

		// Once per frame while a game runs: about that long on the main thread
		void Update(float milliseconds = 3.0f);
		LoadedScene Take(const std::string& path);
		// The scene that was changed for another one, stopped: it is destroyed in the next updates
		void LetGo(Ref<Scene> scene);
		// The game stopped, the project closes. Jobs still running end on their own
		void Cancel();

	private:
		struct Load;
		enum class Stage { Reading, Files, Models, Entities, Systems, Ready, Failed };

		static std::filesystem::path Resolve(const std::string& path);
		void Begin(const std::filesystem::path& file);
		// A little of what is left; false: it has to wait for the workers, or there is nothing else to do
		bool Step();
		void KeepMeshes();

		Ref<Load> m_Load;
		Ref<Scene> m_Leaving;
		std::string m_Requested;
		bool m_HasRequest = false;
	};

}
