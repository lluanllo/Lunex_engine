#pragma once

/**
 * @file SceneSession.h
 * @brief The scene the editor works on and its life: new / open / save of the edited scene,
 * Play / Simulate on a copy of it, Stop back to it, and while playing the scene changes the
 * game asks for (script LoadScene, interface buttons, save games, quit).
 *
 * Whoever shows the scene (panels, selection) listens to OnContextChanged: it fires every
 * time the active scene is replaced.
 */

#include "Core/Core.h"
#include "Core/Timestep.h"
#include "Scene/Core/SceneMode.h"

#include <filesystem>
#include <functional>
#include <string>

namespace Lunex {

	class Scene;
	class EditorCamera;

	class SceneSession {
	public:
		std::function<void(const Ref<Scene>&)> OnContextChanged;
		std::function<void(SceneMode)> OnModeChanged;
		std::function<void()> OnSaved;
		// Before the scene is read or replaced (save, Play, open): the Sequencer takes its preview out of it
		std::function<void()> BeforeUse;

		// The scene shown: the edited one, or its running copy
		const Ref<Scene>& Active() const { return m_Active; }
		// The scene being edited (the one saved)
		const Ref<Scene>& Edited() const { return m_Edited; }
		// File of the edited scene (empty: never saved)
		const std::filesystem::path& Path() const { return m_Path; }
		void SetPath(const std::filesystem::path& path) { m_Path = path; }

		SceneMode Mode() const { return m_Mode; }
		bool IsEditing() const { return m_Mode == SceneMode::Edit; }
		bool IsPlaying() const { return m_Mode == SceneMode::Play; }

		// New scenes start with the size of the viewport
		void SetViewportSize(uint32_t width, uint32_t height) { m_ViewportWidth = width; m_ViewportHeight = height; }

		// Edited scene
		void New();
		bool Open(const std::filesystem::path& path);
		void OpenWithDialog();
		void Save();              // Save As when it has no file yet
		void SaveAs();
		void SaveTo(const std::filesystem::path& path) const;   // a copy, the edited file stays the same

		// Runtime
		void Play();
		void Simulate();
		void Stop();
		void TogglePlay();        // Play from Edit / Simulate, Stop while playing
		// Play / Simulate held: the scene is drawn but nothing advances (Edit: nothing to pause)
		void TogglePause();
		bool IsPaused() const;
		void StepFrame();         // while paused: one frame (1/60 s) and paused again
		// One frame of the active scene: edit (camera only), simulation or game
		void Update(Timestep ts, EditorCamera& camera);
		// While playing: apply the scene changes the game asked for this frame
		void ProcessRuntimeRequests();

	private:
		void SetActive(const Ref<Scene>& scene);
		void SetMode(SceneMode mode);
		void Write(const Ref<Scene>& scene, const std::filesystem::path& path) const;
		std::filesystem::path ResolveScenePath(const std::string& path) const;
		Ref<Scene> LoadScene(const std::filesystem::path& path) const;
		// Replaces only the running scene: Stop still returns to the edited one
		void SwapRuntimeScene(const Ref<Scene>& next, const std::string& loadedSlot = "");
		void ProcessScriptRequests();
		void ProcessInterfaceRequests();

		Ref<Scene> m_Active;
		Ref<Scene> m_Edited;
		std::filesystem::path m_Path;
		SceneMode m_Mode = SceneMode::Edit;
		uint32_t m_ViewportWidth = 0;
		uint32_t m_ViewportHeight = 0;
	};

}
