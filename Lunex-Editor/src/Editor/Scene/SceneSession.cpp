#include "stpch.h"
#include "SceneSession.h"

#include "Network/NetSession.h"
#include "PlayNetwork.h"
#include "Editor/Undo/UndoHistory.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/SceneLoader.h"
#include "Scene/World/World.h"
#include "Asset/PrefabLinks.h"
#include "Scene/SaveGame.h"
#include "Scene/Components.h"
#include "Scene/Systems/AudioSystem.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Scene/Systems/UISystem.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/Runtime/GameOptions.h"
#include "Scripting/Runtime/GameSettings.h"
#include "Scripting/Runtime/GameWindow.h"
#include "Project/Project.h"
#include "Utils/PlatformUtils.h"

#include <chrono>

namespace Lunex {

	// ------------------------------------------------------------------------
	// Edited scene
	// ------------------------------------------------------------------------

	Ref<Scene> SceneSession::MakeStarter() {
		Ref<Scene> scene = CreateRef<Scene>();

		Entity camera = scene->CreateEntity("Main Camera");
		camera.AddComponent<CameraComponent>();
		auto& eye = camera.GetComponent<TransformComponent>();
		eye.Translation = { 0.0f, 2.0f, 8.0f };
		eye.Rotation = glm::radians(glm::vec3(-10.0f, 0.0f, 0.0f));

		Entity sun = scene->CreateEntity("Sun");
		auto& light = sun.AddComponent<LightComponent>(LightType::Directional);
		light.SetIsSunLight(true);
		light.SetLinkToSkyboxRotation(false);   // an HDRI put later is not turned by it
		auto& sky = sun.GetComponent<TransformComponent>();
		sky.Translation = { 0.0f, 5.0f, 0.0f };   // only where its icon is drawn
		sky.Rotation = glm::radians(glm::vec3(-50.0f, 35.0f, 0.0f));   // until the hour of the World's sky turns it
		return scene;
	}

	void SceneSession::New() {
		if (BeforeUse) BeforeUse();
		if (!IsEditing()) Stop();
		m_Edited = MakeStarter();
		World::Get().SetStarterSky();
		m_Edited->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
		m_Path.clear();
		SetActive(m_Edited);
		MarkSaved();   // nothing of the user's in it yet
	}

	bool SceneSession::Open(const std::filesystem::path& path) {
		if (BeforeUse) BeforeUse();
		if (!IsEditing()) Stop();
		if (path.extension().string() != ".lunex") {
			LNX_LOG_WARN("Could not load {0} - not a scene file", path.filename().string());
			return false;
		}
		m_Opening.clear();
		Ref<Scene> scene = LoadScene(path);
		if (!scene) return false;
		Adopt(scene, path);
		return true;
	}

	void SceneSession::BeginOpen(const std::filesystem::path& path) {
		if (BeforeUse) BeforeUse();
		if (!IsEditing()) Stop();
		m_Opening.clear();
		if (path.extension().string() != ".lunex") {
			LNX_LOG_WARN("Could not load {0} - not a scene file", path.filename().string());
			return;
		}
		m_Opening = std::filesystem::absolute(path);
		SceneLoader::Get().Request(m_Opening.string());
	}

	SceneSession::Opening SceneSession::UpdateOpen(float milliseconds) {
		if (m_Opening.empty()) return Opening::Failed;
		SceneLoader& loader = SceneLoader::Get();
		loader.Update(milliseconds);
		const SceneLoader::Status status = loader.GetStatus();
		// (its systems are made ready to play: not needed to edit it)
		if (status.Progress >= 0.0f && status.Progress < 0.9f) return Opening::Busy;
		const std::filesystem::path path = std::exchange(m_Opening, {});
		const LoadedScene loaded = status.Progress < 0.0f ? LoadedScene{} : loader.Take(path.string());
		loader.Cancel();
		if (!loaded) {
			LNX_LOG_ERROR("Could not open the scene {0}", path.string());
			return Opening::Failed;
		}
		if (BeforeUse) BeforeUse();
		loaded.ApplySettings();
		Adopt(loaded.World, path);
		return Opening::Done;
	}

	void SceneSession::Adopt(const Ref<Scene>& scene, const std::filesystem::path& path) {
		m_Edited = scene;
		m_Edited->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
		m_Path = path;
		SetActive(m_Edited);
		MarkSaved();
		if (OnOpened) OnOpened();
	}

	void SceneSession::RequestNew() {
		Confirm([this] { New(); });
	}

	void SceneSession::RequestOpen(const std::filesystem::path& path) {
		Confirm([this, path] { if (OnOpenRequested) OnOpenRequested(path); else Open(path); });
	}

	// The file first: cancelling the dialog must not have discarded anything
	void SceneSession::RequestOpenWithDialog() {
		if (OnAskOpenPath) {
			OnAskOpenPath(m_Path, [this](const std::filesystem::path& path) { RequestOpen(path); });
			return;
		}
		const std::string path = FileDialogs::OpenFile(kFileFilter);
		if (!path.empty()) RequestOpen(path);
	}

	void SceneSession::Save(std::function<void(bool saved)> then) {
		if (m_Path.empty()) {
			SaveAs(std::move(then));
			return;
		}
		const bool saved = SaveFile(m_Path);
		if (then) then(saved);
	}

	void SceneSession::SaveAs(std::function<void(bool saved)> then) {
		auto write = [this, then](const std::filesystem::path& chosen) {
			std::filesystem::path path = chosen;
			if (path.extension() != ".lunex") path += ".lunex";   // else it could not be opened again
			const bool saved = SaveFile(path);
			if (then) then(saved);
		};
		auto cancelled = [then] { if (then) then(false); };
		if (OnAskSavePath) {
			OnAskSavePath(m_Path, write, cancelled);
			return;
		}
		const std::string chosen = FileDialogs::SaveFile(kFileFilter);
		if (chosen.empty()) cancelled();
		else write(chosen);
	}

	bool SceneSession::SaveFile(const std::filesystem::path& path) {
		if (!SaveTo(path)) return false;
		const std::filesystem::path previous = m_Path;
		m_Path = path;
		FlushChanges();
		MarkSaved();
		if (OnSaved) OnSaved(previous);
		return true;
	}

	// Always the edited scene: the one that is playing is a copy, with whatever the game did to it
	bool SceneSession::SaveTo(const std::filesystem::path& path) const {
		const bool written = Write(m_Edited, path);
		if (written && !IsEditing()) LNX_LOG_INFO("Saved the edited scene, without what changed while playing");
		return written;
	}

	bool SceneSession::Write(const Ref<Scene>& scene, const std::filesystem::path& path) const {
		if (BeforeUse) BeforeUse();
		if (scene) PrefabLinks::BeforeSave(*scene);   // linked copies record what they changed
		return SceneSerializer(scene).Serialize(path.string());
	}

	// ------------------------------------------------------------------------
	// Unsaved changes
	// ------------------------------------------------------------------------

	bool SceneSession::IsModified() const {
		return m_ForcedModified || m_SettingsChanged || UndoHistory::Get().SceneRevision() != m_SavedRevision;
	}

	void SceneSession::MarkSaved() {
		UndoHistory::Get().Adopt(m_Edited);   // a new scene: the history starts here
		m_SavedRevision = UndoHistory::Get().SceneRevision();
		m_SavedSettings.reset();
		m_SettingsChanged = false;
		m_ForcedModified = false;
	}

	void SceneSession::TrackChanges(float deltaSeconds) {
		if (!IsEditing()) return;   // a running game may change them, and Stop puts them back
		m_SettingsTimer += deltaSeconds;
		if (m_SavedSettings && m_SettingsTimer < 0.5f) return;
		m_SettingsTimer = 0.0f;
		const std::string now = SceneSerializer::SettingsToText();
		if (!m_SavedSettings) m_SavedSettings = now;
		m_SettingsChanged = now != *m_SavedSettings;
	}

	void SceneSession::FlushChanges() {
		if (BeforeUse) BeforeUse();
		UndoHistory::Get().Flush(m_Edited);
		m_SettingsTimer = 1.0f;
		TrackChanges(0.0f);
	}

	// ------------------------------------------------------------------------
	// Runtime
	// ------------------------------------------------------------------------

	// The window a game of this project would start with (here none changes), and the options its
	// player saved: on top of the project's settings until the game stops
	static void BeginGameOptions() {
		GameWindow::State window;
		if (Project::GetActive()) {
			const ProjectConfig& config = Project::GetActive()->GetConfig();
			if (config.Width && config.Height) { window.Width = static_cast<int>(config.Width); window.Height = static_cast<int>(config.Height); }
			window.VSync = config.VSync;
		}
		GameWindow::Begin(window, GameWindow::QueryScreen(), false);
		GameSettings::AcceptAll();
		GameOptions::Begin();
		GameOptions::Apply();
	}

	void SceneSession::Play() {
		if (BeforeUse) BeforeUse();
		StopHearing();   // before the game makes its first sound
		if (m_Mode == SceneMode::Simulate) Stop();

		// What a save slot of this game remembers as its scene
		std::string current;
		if (!m_Path.empty() && Project::GetActive()) {
			std::error_code error;
			const auto relative = std::filesystem::relative(m_Path, Project::GetActiveAssetDirectory(), error);
			current = error || relative.empty() ? m_Path.string() : relative.generic_string();
		}
		SaveGame::SetCurrentScene(current);
		SaveGame::ClearValues();
		UISystem::Reset();
		m_PlaySettings = SceneSerializer::SettingsToText();
		BeginGameOptions();

		const auto started = std::chrono::steady_clock::now();
		Ref<Scene> running = Scene::Copy(m_Edited);
		const auto copied = std::chrono::steady_clock::now();
		running->OnRuntimeStart();
		LNX_LOG_INFO("Play: scene copied in {0} ms, started in {1} ms",
			std::chrono::duration<float, std::milli>(copied - started).count(),
			std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - copied).count());
		SetMode(SceneMode::Play);
		SetActive(running);

		// Multiplayer Play: this editor hosts, a game window for each other player joins it
		if (PlayNetwork::Get().Players > 1) {
			std::string error;
			if (!PlayNetwork::Start(m_Path, error)) LNX_LOG_ERROR("Play: multiplayer did not start: {0}", error);
		}
	}

	void SceneSession::Simulate() {
		if (BeforeUse) BeforeUse();
		StopHearing();
		if (m_Mode == SceneMode::Play) Stop();
		m_PlaySettings = SceneSerializer::SettingsToText();
		Ref<Scene> running = Scene::Copy(m_Edited);
		running->OnSimulationStart();
		SetMode(SceneMode::Simulate);
		SetActive(running);
	}

	void SceneSession::Stop() {
		m_Change.Cancel();
		SceneLoader::Get().Cancel();
		if (m_Mode == SceneMode::Play) m_Active->OnRuntimeStop();
		else if (m_Mode == SceneMode::Simulate) m_Active->OnSimulationStop();
		else return;
		NetSession::Shutdown();   // the game ended: no session outlives Play (the client windows quit with it)
		PlayNetwork::Stop();
		UISystem::Reset();
		RestoreEditedSettings();
		SetMode(SceneMode::Edit);
		SetActive(m_Edited);
	}

	// The World and the shadows are one for the engine: a scene the game loaded left its own there, and the next
	// save would have written them into the edited scene
	void SceneSession::RestoreEditedSettings() {
		if (SceneSerializer::SettingsToText() != m_PlaySettings) SceneSerializer::SettingsFromText(m_PlaySettings);
	}

	void SceneSession::TogglePlay() {
		if (m_Mode == SceneMode::Play) Stop();
		else Play();
	}

	void SceneSession::TogglePause() {
		if (IsEditing() || !m_Active || m_Change.Holds()) return;
		m_Active->SetPaused(!m_Active->IsPaused());
		LNX_LOG_INFO("{0} {1}", SceneModeToString(m_Mode), m_Active->IsPaused() ? "paused" : "resumed");
	}

	bool SceneSession::IsPaused() const {
		return !IsEditing() && m_Active && m_Active->IsPaused() && !m_Change.Holds();   // (the loading screen holds it)
	}

	void SceneSession::StepFrame() {
		if (IsPaused()) m_Active->StepFrame();
	}

	void SceneSession::StopHearing() {
		if (!m_Heard) return;
		if (auto* audio = m_Heard->GetSystem<AudioSystem>()) audio->EndAudition();
		m_Heard.reset();
	}

	void SceneSession::Hear(Timestep ts, const EditorCamera& camera) {
		if (!m_Hear || !IsEditing()) { StopHearing(); return; }
		if (m_Heard != m_Active) StopHearing();   // another one was opened
		m_Heard = m_Active;
		if (auto* audio = m_Heard->GetSystem<AudioSystem>()) audio->Audition(glm::inverse(camera.GetViewMatrix()), ts);
	}

	void SceneSession::Update(Timestep ts, EditorCamera& camera) {
		Hear(ts, camera);
		m_FrameSeconds = ts.GetSeconds();
		switch (m_Mode) {
			case SceneMode::Edit:     m_Active->OnUpdateEditor(ts, camera); break;
			case SceneMode::Simulate: m_Active->OnUpdateSimulation(ts, camera); break;
			case SceneMode::Play:
				m_Active->OnUpdateRuntime(ts);
				// A game without a camera is seen from the editor's
				if (auto* renderSystem = m_Active->GetSystem<SceneRenderSystem>(); renderSystem && !m_Active->GetPrimaryCameraEntity()) renderSystem->RenderScene(camera);
				break;
		}
	}

	void SceneSession::ProcessRuntimeRequests() {
		if (!IsPlaying()) return;
		if (m_Change.Update(m_FrameSeconds)) {
			const std::string scene = m_Change.GetScene();
			const bool changed = ChangeTo(scene, m_Change.GetSlot());
			if (!changed) LNX_LOG_ERROR("Could not load the scene {0}", scene);
			m_Change.Taken(changed);
		}
		m_Change.HoldStill(*m_Active);
		ProcessScriptRequests();
		ProcessInterfaceRequests();
		if (IsPlaying() && !m_Change.IsLoading()) SceneLoader::Get().Update();   // (the change does it)
	}

	bool SceneSession::GoTo(const std::string& scene, const std::string& loadedSlot) {
		if (!m_Change.Begin(scene, loadedSlot)) return ChangeTo(scene, loadedSlot);
		m_Change.HoldStill(*m_Active);
		return true;
	}

	bool SceneSession::ChangeTo(const std::string& scene, const std::string& loadedSlot) {
		LoadedScene next = SceneLoader::Get().Take(scene);
		// Saved from a scene that was never written to disk: the one being edited (without a reader)
		if (!next && !loadedSlot.empty()) next.World = Scene::Copy(m_Edited);
		if (!next) return false;
		SaveGame::SetCurrentScene(scene);
		SwapRuntimeScene(next, loadedSlot);
		LNX_LOG_INFO("LoadScene: switched to {0}", scene);
		return true;
	}

	void SceneSession::ProcessScriptRequests() {
		std::string requested;
		if (!ScriptingEngine::ConsumePendingSceneLoad(requested)) return;
		if (!GoTo(requested)) LNX_LOG_ERROR("LoadScene: scene not found: {0}", requested);
	}

	void SceneSession::ProcessInterfaceRequests() {
		using ClickAction = UIElementComponent::ClickAction;
		for (const UISystem::Action& action : UISystem::ConsumeActions()) {
			switch (action.Type) {
				case ClickAction::LoadScene: {
					if (!GoTo(action.Target)) { LNX_LOG_ERROR("UI: scene not found: {0}", action.Target); break; }
					return;   // the other actions belonged to the previous scene
				}
				case ClickAction::Pause: Scene::SetTimeScale(0.0f); break;
				case ClickAction::Resume: Scene::SetTimeScale(1.0f); break;
				case ClickAction::QuitGame: Scene::RequestQuit(); break;
				case ClickAction::SaveGame: SaveGame::Save(*m_Active, action.Target.empty() ? "slot1" : action.Target); break;
				case ClickAction::LoadGame: SaveGame::RequestLoad(action.Target.empty() ? "slot1" : action.Target); break;
				default: break;
			}
		}

		std::string slot, scene;
		if (SaveGame::ConsumePendingLoad(slot, scene)) GoTo(scene, slot);
		if (Scene::ConsumeQuitRequest()) Stop();
	}

	void SceneSession::SwapRuntimeScene(const LoadedScene& loaded, const std::string& loadedSlot) {
		const Ref<Scene>& next = loaded.World;
		m_Active->OnRuntimeStop();
		if (loaded.Reader) loaded.ApplySettings();
		else RestoreEditedSettings();
		next->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
		if (!loadedSlot.empty()) SaveGame::Restore(*next, loadedSlot);
		GameOptions::Apply();   // went back with the last scene
		next->OnRuntimeStart();
		if (!loadedSlot.empty()) SaveGame::RestoreVelocities(*next, loadedSlot);
		SceneLoader::Get().LetGo(m_Active);   // (what plays is always a copy, never the edited scene)
		SetActive(next);
	}

	// ------------------------------------------------------------------------
	// Helpers
	// ------------------------------------------------------------------------

	void SceneSession::SetActive(const Ref<Scene>& scene) {
		m_Active = scene;
		if (OnContextChanged) OnContextChanged(scene);
	}

	void SceneSession::SetMode(SceneMode mode) {
		m_Mode = mode;
		if (OnModeChanged) OnModeChanged(mode);
	}

	Ref<Scene> SceneSession::LoadScene(const std::filesystem::path& path) const {
		Ref<Scene> scene = CreateRef<Scene>();
		if (!SceneSerializer(scene).Deserialize(path.string())) return nullptr;
		return scene;
	}

}
