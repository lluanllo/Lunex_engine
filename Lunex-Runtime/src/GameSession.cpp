#include "stpch.h"
#include "GameSession.h"

#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SaveGame.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"
#include "Scripting/ScriptingEngine.h"

namespace Lunex {

	bool GameSession::Start(const std::string& scene) {
		m_StartScene = scene;
		const LoadedScene loaded = SceneLoader::Get().Take(scene);
		if (!loaded) return false;
		loaded.ApplySettings();
		const Ref<Scene>& first = loaded.World;
		SaveGame::SetCurrentScene(scene);
		SaveGame::ClearValues();
		UISystem::Reset();
		first->OnViewportResize(m_Width, m_Height);
		first->OnRuntimeStart();
		m_Active = first;
		return true;
	}

	void GameSession::Stop() {
		SceneLoader::Get().Cancel();
		if (!m_Active) return;
		m_Active->OnRuntimeStop();
		m_Active = nullptr;
	}

	void GameSession::Update(Timestep ts) {
		if (m_Active) m_Active->OnUpdateRuntime(ts);
	}

	void GameSession::SetViewportSize(uint32_t width, uint32_t height) {
		if (width == m_Width && height == m_Height) return;
		m_Width = width;
		m_Height = height;
		if (m_Active && width > 0 && height > 0) m_Active->OnViewportResize(width, height);
	}

	bool GameSession::ProcessRequests() {
		if (!m_Active) return false;

		std::string requested;
		if (ScriptingEngine::ConsumePendingSceneLoad(requested)) {
			if (!ChangeScene(requested)) LNX_LOG_ERROR("LoadScene: scene not found: {0}", requested);
		}

		using ClickAction = UIElementComponent::ClickAction;
		for (const UISystem::Action& action : UISystem::ConsumeActions()) {
			bool swapped = false;
			switch (action.Type) {
				case ClickAction::LoadScene: {
					swapped = ChangeScene(action.Target);
					if (!swapped) LNX_LOG_ERROR("UI: scene not found: {0}", action.Target);
					break;
				}
				case ClickAction::Pause: Scene::SetTimeScale(0.0f); break;
				case ClickAction::Resume: Scene::SetTimeScale(1.0f); break;
				case ClickAction::QuitGame: Scene::RequestQuit(); break;
				case ClickAction::SaveGame: SaveGame::Save(*m_Active, action.Target.empty() ? "slot1" : action.Target); break;
				case ClickAction::LoadGame: SaveGame::RequestLoad(action.Target.empty() ? "slot1" : action.Target); break;
				default: break;
			}
			if (swapped) break;   // the other actions belonged to the previous scene
		}

		std::string slot, scene;
		if (SaveGame::ConsumePendingLoad(slot, scene)) {
			ChangeScene(scene.empty() ? m_StartScene : scene, slot);
		}

		if (Scene::ConsumeQuitRequest()) {
			Stop();
			return false;
		}
		SceneLoader::Get().Update();
		return true;
	}

	bool GameSession::ChangeScene(const std::string& path, const std::string& loadedSlot) {
		const LoadedScene loaded = SceneLoader::Get().Take(path);
		if (!loaded) return false;
		const Ref<Scene>& next = loaded.World;
		SaveGame::SetCurrentScene(path);
		m_Active->OnRuntimeStop();
		loaded.ApplySettings();
		next->OnViewportResize(m_Width, m_Height);
		if (!loadedSlot.empty()) SaveGame::Restore(*next, loadedSlot);
		next->OnRuntimeStart();
		if (!loadedSlot.empty()) SaveGame::RestoreVelocities(*next, loadedSlot);
		SceneLoader::Get().LetGo(std::move(m_Active));
		m_Active = next;
		return true;
	}

}
