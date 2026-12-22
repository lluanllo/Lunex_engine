#include "stpch.h"
#include "ScriptingEngine.h"
#include "Bindings/ScriptBindings.h"
#include "Runtime/PlayChanges.h"
#include "Scene/Systems/UISystem.h"
#include "Scene/Systems/AudioSystem.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioWwise.h"
#include "Scene/SaveGame.h"
#include "ScriptBuild.h"
#include "ScriptReflection.h"
#include "Core/Input.h"
#include "Scene/Entity.h"
#include "Physics/Physics.h"

#include <glm/glm.hpp>
#include <GLFW/glfw3.h>
#include <box2d/box2d.h>
#include <filesystem>
#include <fstream>

// Forward declare ConsolePanel for compilation messages
namespace Lunex {
	class ConsolePanel;
}

// Console logging helper - defined later to avoid header dependency
static void LogToConsole(const std::string& message, bool isError = false, bool isWarning = false);
static void LogCompileStart(const std::string& scriptName);
static void LogCompileSuccess(const std::string& scriptName);
static void LogCompileError(const std::string& scriptName, const std::string& error);
static void LogScriptMessage(const std::string& message, int level);

namespace Lunex {

	// Scene change requested from a script, consumed by the host (editor/runtime) at frame end
	static std::string s_PendingSceneLoad;
	static std::mutex s_PendingSceneMutex;

	ScriptingEngine::ScriptingEngine() {
	}

	ScriptingEngine::~ScriptingEngine() {
		// Limpiar scripts al destruir
		if (m_EngineContext) {
			for (auto& [uuid, plugin] : m_ScriptInstances) {
				if (plugin) {
					plugin->OnPlayModeExit();
					plugin->Unload();
				}
			}
			m_ScriptInstances.clear();
		}
	}

	void ScriptingEngine::Initialize(Scene* scene) {
		m_CurrentScene = scene;
		ScriptBindings::State().CurrentScene = scene;

		m_EngineContext = std::make_unique<EngineContext>();
		ScriptBindings::BindCore(*m_EngineContext);
		ScriptBindings::BindTransform(*m_EngineContext);
		ScriptBindings::BindInput(*m_EngineContext);
		ScriptBindings::BindPhysics2D(*m_EngineContext);
		ScriptBindings::BindPhysics3D(*m_EngineContext);
		ScriptBindings::BindAnimation(*m_EngineContext);
		ScriptBindings::BindMaterials(*m_EngineContext);
		ScriptBindings::BindParticles(*m_EngineContext);

		static GameServices services{};
		services.Size = sizeof(GameServices);
		ScriptBindings::BindGameServices(services);
		ScriptBindings::BindAudio(services);
		ScriptBindings::BindCharacters(services);
		ScriptBindings::BindSceneService();
		ScriptBindings::BindLightService();
		ScriptBindings::BindCameraService();
		ScriptBindings::BindTextService();
		ScriptBindings::BindSpriteService();
		ScriptBindings::BindRagdollService();
		ScriptBindings::BindRigService();
		ScriptBindings::BindShapeKeyService();
		ScriptBindings::BindInterfaceService();
		ScriptBindings::BindGameplayService();
		ScriptBindings::BindBehaviorService();
		ScriptBindings::BindSequenceService();
		ScriptBindings::BindNavigationService();
		ScriptBindings::BindMusicService();
		ScriptBindings::BindNetworkService();
		ScriptBindings::BindAnimatorService();
		ScriptBindings::BindWorldService();
		ScriptBindings::BindSettingsService();
		services.GetService = &ScriptBindings::FindService;
		m_EngineContext->services = &services;
	}

	void ScriptingEngine::RequestSceneLoad(const std::string& scenePath) {
		std::scoped_lock lock(s_PendingSceneMutex);
		s_PendingSceneLoad = scenePath;
	}

	bool ScriptingEngine::ConsumePendingSceneLoad(std::string& outScenePath) {
		std::scoped_lock lock(s_PendingSceneMutex);
		if (s_PendingSceneLoad.empty()) return false;
		outScenePath = std::move(s_PendingSceneLoad);
		s_PendingSceneLoad.clear();
		return true;
	}

	void ScriptingEngine::OnScriptsStart(entt::registry& registry) {
		// Script callbacks resolve entities through ScriptBindings::State().CurrentScene: bind it to *this* engine's scene
		ScriptBindings::State().CurrentScene = m_CurrentScene;
// ===== PARALLELIZED SCRIPT COMPILATION =====
		// Collect all scripts that need compilation
		struct ScriptCompileTask {
			uint32_t EntityRaw;  // Store as uint32_t instead of entt::entity
			size_t ScriptIndex;
			std::string ScriptPath;
			uint64_t EntityID;
		};
		
		std::vector<ScriptCompileTask> compileTasks;
		
		// Iterar por todas las entidades con ScriptComponent
		auto view = registry.view<ScriptComponent, IDComponent>();
		view.each([&](auto entityHandle, auto& scriptComp, auto& idComp) {
			// ===== ITERAR POR TODOS LOS SCRIPTS DE LA ENTIDAD =====
			for (size_t i = 0; i < scriptComp.GetScriptCount(); i++) {
				const std::string& scriptPath = scriptComp.GetScriptPath(i);
				
				if (scriptPath.empty()) {
					continue;
				}

				if (scriptComp.AutoCompile || ScriptBuild::IsPrebuiltOnly()) {   // an exported game always uses its DLLs
					compileTasks.push_back({ 
						static_cast<uint32_t>(entityHandle), 
						i, 
						scriptPath, 
						static_cast<uint64_t>(idComp.ID)
					});
				}
			}
		});

		// ===== COMPILE ALL SCRIPTS IN PARALLEL =====
		if (!compileTasks.empty()) {
			LNX_LOG_INFO("?? Compiling {0} scripts in parallel...", compileTasks.size());
			
			// Use shared_ptr to safely share data across threads
			auto compiledResults = std::make_shared<std::vector<std::pair<size_t, std::string>>>(compileTasks.size());
			
			auto counter = JobSystem::Get().CreateCounter(static_cast<int32_t>(compileTasks.size()));
			
			for (size_t taskIdx = 0; taskIdx < compileTasks.size(); ++taskIdx) {
				const auto& task = compileTasks[taskIdx];
				
				JobSystem::Get().Schedule(
					[this, task, taskIdx, compiledResults]() {
						std::string dllPath;
						if (CompileScript(task.ScriptPath, dllPath)) {
							(*compiledResults)[taskIdx] = { taskIdx, dllPath };
							LNX_LOG_INFO("? Script #{0} compiled: {1}", task.ScriptIndex + 1, dllPath);
						}
						else {
							(*compiledResults)[taskIdx] = { taskIdx, "" };
							LNX_LOG_ERROR("? Failed to compile script #{0}: {1}", task.ScriptIndex + 1, task.ScriptPath);
						}
					},
					nullptr,
					counter,
					JobPriority::High  // High priority for compilation
				);
			}
			
			// Wait for all compilations to complete
			JobSystem::Get().Wait(counter);
			
			// Apply results back to components (main thread only)
			for (size_t i = 0; i < compileTasks.size(); ++i) {
				const auto& task = compileTasks[i];
				const auto& [idx, dllPath] = (*compiledResults)[i];
				
				// Reconstruct entity handle
				entt::entity entity = static_cast<entt::entity>(task.EntityRaw);
				
				// Find entity again (might have been destroyed)
				if (!registry.valid(entity)) {
					continue;
				}
				
				auto& scriptComp = registry.get<ScriptComponent>(entity);
				
				if (!dllPath.empty()) {
					// Update DLL path in the component
					if (task.ScriptIndex < scriptComp.CompiledDLLPaths.size()) {
						scriptComp.CompiledDLLPaths[task.ScriptIndex] = dllPath;
					}
				}
			}
			
			LNX_LOG_INFO("? All scripts compiled in parallel");
		}

		// ===== LOAD COMPILED SCRIPTS (sequential for now, DLL loading is not thread-safe) =====
		view.each([&](auto entityHandle, auto& scriptComp, auto& idComp) {
			for (size_t i = 0; i < scriptComp.GetScriptCount(); i++) {
				const std::string& scriptPath = scriptComp.GetScriptPath(i);
				
				if (scriptPath.empty()) {
					continue;
				}

				// Si no hay DLL compilada, saltar
				if (i >= scriptComp.CompiledDLLPaths.size() || scriptComp.CompiledDLLPaths[i].empty()) {
					LNX_LOG_WARN("No compiled DLL for script #{0}: {1}", i + 1, scriptPath);
					continue;
				}

				// Cargar script
				auto plugin = std::make_unique<ScriptPlugin>();

				// Establecer CurrentEntity antes de cargar el script
				m_EngineContext->CurrentEntity = ScriptBindings::HandleOf(entityHandle);
				ScriptBindings::State().LoadingScript = i;

				// Load a private copy so the original DLL can be recompiled while playing
				std::string loadPath = ScriptBuild::MakeLoadableCopy(scriptComp.CompiledDLLPaths[i]);
				if (plugin->Load(loadPath, m_EngineContext.get())) {
					plugin->OnPlayModeEnter();
					
					// Actualizar estado en el componente
					if (i < scriptComp.ScriptLoadedStates.size()) {
						scriptComp.ScriptLoadedStates[i] = true;
					}
					if (i < scriptComp.ScriptPluginInstances.size()) {
						scriptComp.ScriptPluginInstances[i] = plugin.get();
					}

					// Guardar el plugin en el mapa usando UUID + índice
					uint64_t uniqueKey = ((uint64_t)idComp.ID << 32) | i;
					m_ScriptInstances[uniqueKey] = std::move(plugin);

					LNX_LOG_INFO("Script #{0} loaded and started: {1}", i + 1, scriptComp.CompiledDLLPaths[i]);
				}
				else {
					LNX_LOG_ERROR("Failed to load script #{0}: {1}", i + 1, scriptComp.CompiledDLLPaths[i]);
				}
			}
		});
	}

	void ScriptingEngine::OnScriptsStop(entt::registry& registry) {
		ScriptBindings::State().CurrentScene = m_CurrentScene;
// Detener todos los scripts
		for (auto& [uuid, plugin] : m_ScriptInstances) {
			if (plugin) {
				plugin->OnPlayModeExit();
				plugin->Unload();
			}
		}

		// Limpiar el mapa
		m_ScriptInstances.clear();
		// What the game changed outside the scene (world, project settings) goes back
		PlayChanges::Undo();

		// Remove the private DLL copies loaded this session (FreeLibrary already happened)
		registry.view<ScriptComponent>().each([](auto, auto& sc) {
			for (const auto& dll : sc.CompiledDLLPaths) {
				if (!dll.empty()) ScriptBuild::CleanupLoadableCopies(dll);
			}
		});

		// Marcar todos los componentes como descargados
		auto view = registry.view<ScriptComponent>();
		view.each([&](auto entityHandle, auto& scriptComp) {
			// Limpiar estados de todos los scripts
			for (size_t i = 0; i < scriptComp.ScriptLoadedStates.size(); i++) {
				scriptComp.ScriptLoadedStates[i] = false;
			}
			for (size_t i = 0; i < scriptComp.ScriptPluginInstances.size(); i++) {
				scriptComp.ScriptPluginInstances[i] = nullptr;
			}
		});
	}

	void ScriptingEngine::OnScriptsUpdate(float deltaTime) {
		// Actualizar deltaTime global
		ScriptBindings::State().DeltaTime = deltaTime;
		ScriptBindings::State().CurrentScene = m_CurrentScene;

		if (m_ScriptInstances.empty()) {
			return;
		}
		
		// Collect all valid scripts
		std::vector<ScriptPlugin*> activeScripts;
		activeScripts.reserve(m_ScriptInstances.size());
		
		for (auto& [uuid, plugin] : m_ScriptInstances) {
			if (plugin && plugin->IsLoaded()) {
				activeScripts.push_back(plugin.get());
			}
		}
		
		if (activeScripts.empty()) {
			return;
		}
		
		// Update all scripts sequentially - scripts access the entt registry
		// via EngineContext callbacks which is NOT thread-safe
		for (auto* plugin : activeScripts) {
			if (plugin && plugin->IsLoaded()) {
				plugin->Update(deltaTime);
			}
		}
	}

	bool ScriptingEngine::CompileScript(const std::string& scriptPath, std::string& outDLLPath) {
		// Robust pipeline: path resolution, MSVC discovery, per-script temp dirs, status for the UI
		return ScriptBuild::Compile(ScriptBuild::ResolveScriptPath(scriptPath), outDLLPath);
	}

}
