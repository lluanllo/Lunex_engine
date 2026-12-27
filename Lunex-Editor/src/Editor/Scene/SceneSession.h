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
#include "Scene/SceneChange.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace Lunex {

	class Scene;
	class EditorCamera;
	struct LoadedScene;

	class SceneSession {
	public:
		std::function<void(const Ref<Scene>&)> OnContextChanged;
		std::function<void(SceneMode)> OnModeChanged;
		// The edited scene was written by Save / Save As (`previous`: its file before, empty: none)
		std::function<void(const std::filesystem::path& previous)> OnSaved;
		// A scene file was opened
		std::function<void()> OnOpened;
		// Asks before the edited scene is thrown away (unsaved changes), then runs `discard`
		// or not. Empty: it runs at once. `project`: the documents of the asset editors go too
		std::function<void(std::function<void()> discard, bool project)> Guard;
		// Before the scene is read or replaced (save, Play, open): the Sequencer takes its preview out of it
		std::function<void()> BeforeUse;
		// Who asks the user for the file to save to / to open (empty: the system's dialogs).
		// The answer may come frames later
		std::function<void(const std::filesystem::path& current, std::function<void(const std::filesystem::path&)> chosen,
			std::function<void()> cancelled)> OnAskSavePath;
		std::function<void(const std::filesystem::path& current, std::function<void(const std::filesystem::path&)> chosen)> OnAskOpenPath;

		static constexpr const char* kFileFilter = "Lunex Scene (*.lunex)\0*.lunex\0";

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

		// Edited scene. Request*: what the user asks for (guarded); New / Open: unconditional
		void RequestNew();
		void RequestOpen(const std::filesystem::path& path);
		void RequestOpenWithDialog();
		void Confirm(std::function<void()> discard, bool project = false) { if (Guard) Guard(std::move(discard), project); else discard(); }
		void New();
		// What a new scene has in it: a camera and a sun, so the first object added is seen
		static Ref<Scene> MakeStarter();
		bool Open(const std::filesystem::path& path);
		// The same a little per frame, while a loading screen is shown: Update until it is not Busy.
		// What was open stays until then
		enum class Opening { Busy, Done, Failed };
		void BeginOpen(const std::filesystem::path& path);
		Opening UpdateOpen(float milliseconds);
		// Who opens what the user asks for (empty: Open, at once)
		std::function<void(const std::filesystem::path&)> OnOpenRequested;
		// With a file: written at once. Without: Save As. `then` gets whether it was saved,
		// after the user chose the file (or cancelled)
		void Save(std::function<void(bool saved)> then = {});
		void SaveAs(std::function<void(bool saved)> then = {});
		bool SaveTo(const std::filesystem::path& path) const;   // a copy, the edited file stays the same

		// ---- Unsaved changes ----
		bool IsModified() const;
		// Once per frame: notices changes of the scene's settings (World, shadows)
		void TrackChanges(float deltaSeconds);
		// Compares everything now, so IsModified is exact (before asking or saving)
		void FlushChanges();
		// The content differs from the file whatever the history says (recovered autosave)
		void MarkModified() { m_ForcedModified = true; }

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
		// While editing: the sounds of the scene, heard from the camera
		void SetHeard(bool heard) { m_Hear = heard; }
		// While playing: apply the scene changes the game asked for this frame
		void ProcessRuntimeRequests();
		// The loading screen of the game that plays
		SceneChange& Loading() { return m_Change; }

	private:
		void SetActive(const Ref<Scene>& scene);
		void Hear(Timestep ts, const EditorCamera& camera);
		void StopHearing();
		void SetMode(SceneMode mode);
		bool Write(const Ref<Scene>& scene, const std::filesystem::path& path) const;
		bool SaveFile(const std::filesystem::path& path);
		void MarkSaved();
		void Adopt(const Ref<Scene>& scene, const std::filesystem::path& path);
		Ref<Scene> LoadScene(const std::filesystem::path& path) const;
		// Replaces only the running scene: Stop still returns to the edited one
		void SwapRuntimeScene(const LoadedScene& loaded, const std::string& loadedSlot = "");
		// Behind the loading screen, or at once. False: there is no such scene
		bool GoTo(const std::string& scene, const std::string& loadedSlot = {});
		bool ChangeTo(const std::string& scene, const std::string& loadedSlot);
		void ProcessScriptRequests();
		void ProcessInterfaceRequests();
		void RestoreEditedSettings();

		Ref<Scene> m_Active;
		Ref<Scene> m_Edited;
		Ref<Scene> m_Heard;   // the one sounding while it is edited
		bool m_Hear = false;
		std::filesystem::path m_Path;
		std::filesystem::path m_Opening;   // BeginOpen
		SceneMode m_Mode = SceneMode::Edit;
		SceneChange m_Change;
		float m_FrameSeconds = 0.0f;
		uint32_t m_ViewportWidth = 0;
		uint32_t m_ViewportHeight = 0;

		uint64_t m_SavedRevision = 0;               // UndoHistory::SceneRevision of the file
		std::optional<std::string> m_SavedSettings;  // taken on the first frame of the scene
		bool m_SettingsChanged = false;
		bool m_ForcedModified = false;
		float m_SettingsTimer = 0.0f;
		std::string m_PlaySettings;                  // World and shadows of the edited scene, when Play or Simulate began
	};

}
