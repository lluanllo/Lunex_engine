#include "stpch.h"
#include "GameSession.h"

#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/SaveGame.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"
#include "Scripting/ScriptingEngine.h"
#include "Project/Project.h"

namespace Lunex {

	bool GameSession::Start(const std::string& scene) {
		m_StartScene = scene;
		Ref<Scene> first = LoadScene(scene);
		if (!first) return false;
		SaveGame::SetCurrentScene(scene);
		SaveGame::ClearValues();
		UISystem::ConsumeActions();
		first->OnViewportResize(m_Width, m_Height);
		first->OnRuntimeStart();
		m_Active = first;
		return true;
	}

	void GameSession::Stop() {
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
			if (Ref<Scene> next = LoadScene(requested)) {
				SaveGame::SetCurrentScene(requested);
				Swap(next);
			}
			else LNX_LOG_ERROR("LoadScene: scene not found: {0}", requested);
		}

		using ClickAction = UIElementComponent::ClickAction;
		for (const UISystem::Action& action : UISystem::ConsumeActions()) {
			bool swapped = false;
			switch (action.Type) {
				case ClickAction::LoadScene: {
					Ref<Scene> next = LoadScene(action.Target);
					if (!next) { LNX_LOG_ERROR("UI: scene not found: {0}", action.Target); break; }
					SaveGame::SetCurrentScene(action.Target);
					Swap(next);
					swapped = true;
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
			const std::string path = scene.empty() ? m_StartScene : scene;
			if (Ref<Scene> next = LoadScene(path)) {
				SaveGame::SetCurrentScene(path);
				Swap(next, slot);
			}
		}

		if (Scene::ConsumeQuitRequest()) {
			Stop();
			return false;
		}
		return true;
	}

	void GameSession::Swap(const Ref<Scene>& next, const std::string& loadedSlot) {
		m_Active->OnRuntimeStop();
		next->OnViewportResize(m_Width, m_Height);
		if (!loadedSlot.empty()) SaveGame::Restore(*next, loadedSlot);
		next->OnRuntimeStart();
		if (!loadedSlot.empty()) SaveGame::RestoreVelocities(*next, loadedSlot);
		m_Active = next;
	}

	std::filesystem::path GameSession::ResolveScenePath(const std::string& path) const {
		std::filesystem::path scenePath = path;
		if (scenePath.is_relative() && Project::GetActive()) scenePath = Project::GetActiveAssetDirectory() / scenePath;
		return scenePath;
	}

	Ref<Scene> GameSession::LoadScene(const std::string& path) const {
		const std::filesystem::path file = ResolveScenePath(path);
		std::error_code ec;
		if (path.empty() || !std::filesystem::exists(file, ec)) return nullptr;
		Ref<Scene> scene = CreateRef<Scene>();
		if (!SceneSerializer(scene).Deserialize(file.string())) return nullptr;
		return scene;
	}

}
