#include "stpch.h"
#include "ScriptingEngine.h"
#include "Bindings/ScriptBindings.h"
#include "Bindings/ScriptWarnings.h"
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
#include <unordered_set>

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
		// Destroyed without a stop
		for (auto& instance : m_Instances) {
			End(*instance);
			Unload(*instance);
		}
		if (ScriptBindings::State().CurrentScene == m_CurrentScene) ScriptBindings::State().CurrentScene = nullptr;
	}

	void ScriptingEngine::Bind() { ScriptBindings::State().CurrentScene = m_CurrentScene; }

	void ScriptingEngine::Initialize(Scene* scene) {
		m_CurrentScene = scene;   // (it is not the scripts' scene until it starts: another one may be playing)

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
		ScriptBindings::BindDestructionService();
		ScriptBindings::BindSoftBodyService();
		ScriptBindings::BindCableService();
		ScriptBindings::BindFireService();
		ScriptBindings::BindForceService();
		ScriptBindings::BindPostZoneService();
		ScriptBindings::BindDecalService();
		ScriptBindings::BindLooseGroundService();
		ScriptBindings::BindTerrainService();
		ScriptBindings::BindWaterService();
		ScriptBindings::BindStyleService();
		ScriptBindings::BindRigService();
		ScriptBindings::BindShapeKeyService();
		ScriptBindings::BindInterfaceService();
		ScriptBindings::BindGameplayService();
		ScriptBindings::BindBehaviorService();
		ScriptBindings::BindSequenceService();
		ScriptBindings::BindNavigationService();
		ScriptBindings::BindRouteService();
		ScriptBindings::BindMusicService();
		ScriptBindings::BindNetworkService();
		ScriptBindings::BindAnimatorService();
		ScriptBindings::BindWorldService();
		ScriptBindings::BindSettingsService();
		ScriptBindings::BindDataService();
		ScriptBindings::BindProfilerService();
		ScriptBindings::BindReloadService();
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
		ScriptBindings::ResetWarnings();
		m_CompiledDLLs.clear();
		if (m_Ahead && m_Ahead->Pending && JobSystem::Get().Poll(m_Ahead->Pending))
			for (size_t i = 0; i < m_Ahead->Scripts.size(); i++)
				if (const std::string& dll = (*m_Ahead->DLLs)[i]; !dll.empty()) m_CompiledDLLs[m_Ahead->Scripts[i]] = dll;   // (failed: it may be fixed by now)
		m_Ahead.reset();
		m_Pending.clear();
		m_Running = true;
		registry.on_construct<ScriptComponent>().connect<&ScriptingEngine::OnScriptAdded>(*this);

		std::vector<entt::entity> entities;
		for (auto entity : registry.view<ScriptComponent, IDComponent>()) entities.push_back(entity);
		StartScripts(registry, entities);
	}

	void ScriptingEngine::OnScriptsStop(entt::registry& registry) {
		ScriptBindings::State().CurrentScene = m_CurrentScene;
		registry.on_construct<ScriptComponent>().disconnect<&ScriptingEngine::OnScriptAdded>(*this);
		m_Running = false;
		m_Pending.clear();

		// By index: an OnDestroy may destroy other entities, which end their own scripts
		for (size_t i = 0; i < m_Instances.size(); i++) End(*m_Instances[i]);
		for (auto& instance : m_Instances) Unload(*instance);
		m_Instances.clear();
		// What the game changed outside the scene (world, project settings) goes back
		PlayChanges::Undo();

		// Copies an earlier session could not delete
		for (const auto& [script, dll] : m_CompiledDLLs) ScriptBuild::CleanupLoadableCopies(dll);
		m_CompiledDLLs.clear();

		registry.view<ScriptComponent>().each([](auto, auto& component) {
			component.ScriptLoadedStates.assign(component.ScriptLoadedStates.size(), false);
			component.ScriptPluginInstances.assign(component.ScriptPluginInstances.size(), nullptr);
		});
	}

	void ScriptingEngine::OnScriptsUpdate(float deltaTime) {
		// Actualizar deltaTime global
		ScriptBindings::State().DeltaTime = deltaTime;
		ScriptBindings::State().CurrentScene = m_CurrentScene;
		if (!m_Running || !m_CurrentScene) return;

		entt::registry& registry = *m_CurrentScene->GetContext().Registry;
		StartPending(registry);

		// One after another: scripts reach the registry through the engine's functions, which is not thread-safe.
		// Any of them may destroy entities, its own included
		for (size_t i = 0; i < m_Instances.size(); i++) {
			Instance& instance = *m_Instances[i];
			if (instance.Ended) continue;
			if (IsAttached(registry, instance)) instance.Plugin->Update(deltaTime);
			else End(instance);
		}
		UnloadEnded();
	}

	void ScriptingEngine::OnEntityDestroyed(entt::entity entity) {
		if (!m_Running) return;
		ScriptBindings::State().CurrentScene = m_CurrentScene;
		for (size_t i = 0; i < m_Instances.size(); i++)
			if (m_Instances[i]->Entity == entity) End(*m_Instances[i]);
	}

	// ------------------------------------------------------------------------
	// Starting
	// ------------------------------------------------------------------------

	void ScriptingEngine::OnScriptAdded(entt::registry&, entt::entity entity) {
		m_Pending.push_back(entity);   // the component is still empty: whoever adds it fills it now
	}

	void ScriptingEngine::StartPending(entt::registry& registry) {
		if (m_Pending.empty()) return;
		std::vector<entt::entity> entities;
		entities.swap(m_Pending);   // a Start that spawns: those start at the next update
		std::erase_if(entities, [&](entt::entity entity) {
			return !registry.valid(entity) || !registry.all_of<ScriptComponent, IDComponent>(entity);
		});
		StartScripts(registry, entities);
	}

	bool ScriptingEngine::CompileAhead(entt::registry& registry) {
		if (m_Ahead) return m_Ahead->Scripts.empty() || JobSystem::Get().Poll(m_Ahead->Pending);
		std::unordered_set<std::string> scripts;
		registry.view<ScriptComponent>().each([&](auto, const ScriptComponent& component) {
			if (component.AutoCompile || ScriptBuild::IsPrebuiltOnly()) scripts.insert(component.ScriptPaths.begin(), component.ScriptPaths.end());
		});
		scripts.erase("");
		Ahead& ahead = m_Ahead.emplace();
		ahead.Scripts.assign(scripts.begin(), scripts.end());
		if (scripts.empty()) return true;
		ahead.DLLs = CreateRef<std::vector<std::string>>(scripts.size());
		ahead.Pending = JobSystem::Get().CreateCounter(static_cast<int32_t>(scripts.size()));
		// (IO workers: whoever waits for other jobs must not find itself compiling)
		for (size_t i = 0; i < ahead.Scripts.size(); i++)
			JobSystem::Get().ScheduleIO([file = ScriptBuild::ResolveScriptPath(ahead.Scripts[i]), dlls = ahead.DLLs, i] {
				std::string dll;
				if (ScriptBuild::Compile(file, dll)) (*dlls)[i] = dll;
			}, ahead.Pending);
		return false;
	}

	void ScriptingEngine::CompileScripts(entt::registry& registry, const std::vector<entt::entity>& entities) {
		std::vector<std::string> scripts;
		for (entt::entity entity : entities) {
			const auto& component = registry.get<ScriptComponent>(entity);
			if (!component.AutoCompile && !ScriptBuild::IsPrebuiltOnly()) continue;   // an exported game always uses its DLLs
			for (const std::string& script : component.ScriptPaths)
				if (!script.empty() && !m_CompiledDLLs.count(script) && std::find(scripts.begin(), scripts.end(), script) == scripts.end())
					scripts.push_back(script);
		}

		if (!scripts.empty()) {
			LNX_LOG_INFO("Compiling {0} scripts...", scripts.size());
			auto compiled = std::make_shared<std::vector<std::string>>(scripts.size());
			auto counter = JobSystem::Get().CreateCounter(static_cast<int32_t>(scripts.size()));
			for (size_t i = 0; i < scripts.size(); ++i) {
				JobSystem::Get().Schedule([this, script = scripts[i], i, compiled]() {
					std::string dll;
					if (CompileScript(script, dll)) (*compiled)[i] = dll;
					else LNX_LOG_ERROR("Failed to compile script: {0}", script);
				}, nullptr, counter, JobPriority::High);
			}
			JobSystem::Get().Wait(counter);
			for (size_t i = 0; i < scripts.size(); ++i) m_CompiledDLLs[scripts[i]] = (*compiled)[i];
		}

		for (entt::entity entity : entities) {
			auto& component = registry.get<ScriptComponent>(entity);
			for (size_t i = 0; i < component.GetScriptCount() && i < component.CompiledDLLPaths.size(); i++)
				if (auto it = m_CompiledDLLs.find(component.ScriptPaths[i]); it != m_CompiledDLLs.end())   // (empty: it failed, no old code runs)
					component.CompiledDLLPaths[i] = it->second;
		}
	}

	void ScriptingEngine::StartScripts(entt::registry& registry, const std::vector<entt::entity>& entities) {
		if (entities.empty()) return;
		CompileScripts(registry, entities);

		for (entt::entity entity : entities) {
			for (size_t i = 0; ; i++) {
				// Looked up each time: the Start of another script may have changed or destroyed it
				ScriptComponent* component = registry.valid(entity) ? registry.try_get<ScriptComponent>(entity) : nullptr;
				if (!component || i >= component->GetScriptCount()) break;
				const std::string source = component->GetScriptPath(i);
				if (source.empty()) continue;
				if (i >= component->CompiledDLLPaths.size() || component->CompiledDLLPaths[i].empty()) {
					LNX_LOG_WARN("No compiled DLL for script #{0}: {1}", i + 1, source);
					continue;
				}
				const std::string dll = component->CompiledDLLPaths[i];

				// In the list before it starts: its Start may destroy its own entity
				auto owned = std::make_unique<Instance>();
				Instance& instance = *owned;
				instance.Entity = entity;
				instance.Index = i;
				instance.Source = source;
				m_Instances.push_back(std::move(owned));

				if (!Open(instance, dll)) {
					LNX_LOG_ERROR("Failed to load script #{0}: {1}", i + 1, dll);
					instance.Ended = true;
					continue;
				}
				Begin(instance);
				if (instance.Ended) continue;
				IsAttached(registry, instance);   // marks it as loaded in the component
				LNX_LOG_INFO("Script #{0} loaded and started: {1}", i + 1, dll);
			}
		}
	}

	bool ScriptingEngine::Open(Instance& instance, const std::string& dll) {
		instance.Build = ScriptBuild::GetStatus(ScriptBuild::ResolveScriptPath(instance.Source)).Build;
		// A private copy, so the original DLL can be recompiled while playing
		const std::string loadPath = ScriptBuild::MakeLoadableCopy(dll);
		if (loadPath != dll) instance.LoadedCopy = loadPath;
		instance.Plugin = std::make_unique<ScriptPlugin>();
		return instance.Plugin->Open(loadPath);
	}

	static std::vector<ScriptReload::Variable> PublicVariables(const ScriptPlugin& plugin) {
		std::vector<ScriptReload::Variable> out;
		for (const VarMetadata& v : plugin.GetModule()->GetPublicVariables())
			out.push_back({ v.Name, static_cast<ScriptFieldType>(v.Type), v.DataPtr });
		return out;
	}

	void ScriptingEngine::Begin(Instance& instance, const ScriptReload::Values* carried) {
		auto& state = ScriptBindings::State();
		m_EngineContext->CurrentEntity = ScriptBindings::HandleOf(instance.Entity);
		state.LoadingScript = instance.Index;
		state.Reloading = carried != nullptr;
		state.Carried = carried;
		state.Kept = &instance.Memory.Kept;
		instance.Plugin->Start(m_EngineContext.get());
		if (instance.Ended) instance.Plugin->OnPlayModeExit();   // destroyed by its own Start
		else instance.Plugin->OnPlayModeEnter();
		state.Reloading = false;
		state.Carried = nullptr;
		state.Kept = nullptr;
		if (!instance.Ended) instance.Memory.AtStart = ScriptReload::ReadAll(PublicVariables(*instance.Plugin));
	}

	// ------------------------------------------------------------------------
	// Replacing
	// ------------------------------------------------------------------------

	size_t ScriptingEngine::ReloadRebuilt() {
		if (!m_Running || !m_CurrentScene) return 0;
		ScriptBindings::State().CurrentScene = m_CurrentScene;
		entt::registry& registry = *m_CurrentScene->GetContext().Registry;

		size_t total = 0;
		std::unordered_map<std::string, ScriptBuildStatus> builds;   // many entities share a script
		std::unordered_map<std::string, size_t> reloaded;
		for (size_t i = 0; i < m_Instances.size(); i++) {
			const Instance& instance = *m_Instances[i];
			if (instance.Ended || !IsAttached(registry, instance)) continue;
			auto build = builds.find(instance.Source);
			if (build == builds.end()) build = builds.emplace(instance.Source, ScriptBuild::GetStatus(ScriptBuild::ResolveScriptPath(instance.Source))).first;
			if (build->second.Build == instance.Build || build->second.DllPath.empty()) continue;
			const std::string source = instance.Source;   // (the instance is replaced)
			if (Reload(registry, i)) { reloaded[source]++; total++; }
		}
		UnloadEnded();
		for (const auto& [source, many] : reloaded) LNX_LOG_INFO("Script reloaded while playing: {0} (entities: {1})", source, many);
		return total;
	}

	bool ScriptingEngine::Reload(entt::registry& registry, size_t index) {
		auto next = std::make_unique<Instance>();
		next->Entity = m_Instances[index]->Entity;
		next->Index = m_Instances[index]->Index;
		next->Source = m_Instances[index]->Source;
		const std::string dll = ScriptBuild::GetStatus(ScriptBuild::ResolveScriptPath(next->Source)).DllPath;
		if (!Open(*next, dll)) {
			LNX_LOG_ERROR("The new version of {0} does not load: the earlier one goes on", next->Source);
			m_Instances[index]->Build = next->Build;
			Unload(*next);
			return false;
		}

		Instance& old = *m_Instances[index];
		const ScriptReload::Values carried = ScriptReload::Carry(PublicVariables(*old.Plugin), old.Memory, next->Memory.Changed);
		ScriptBindings::State().Reloading = true;
		End(old);   // OnDestroy
		ScriptBindings::State().Reloading = false;
		if (!IsAttached(registry, *next)) {   // its OnDestroy destroyed the entity
			Unload(*next);
			return false;
		}
		// In its place: scripts keep the order they run in
		Unload(old);
		m_Instances[index] = std::move(next);
		Begin(*m_Instances[index], &carried);
		return true;
	}

	// ------------------------------------------------------------------------
	// Ending
	// ------------------------------------------------------------------------

	bool ScriptingEngine::IsAttached(entt::registry& registry, const Instance& instance) const {
		ScriptComponent* component = registry.valid(instance.Entity) ? registry.try_get<ScriptComponent>(instance.Entity) : nullptr;
		if (!component || component->GetScriptPath(instance.Index) != instance.Source) return false;
		if (instance.Index < component->ScriptPluginInstances.size()) component->ScriptPluginInstances[instance.Index] = instance.Plugin.get();
		if (instance.Index < component->ScriptLoadedStates.size()) component->ScriptLoadedStates[instance.Index] = true;
		return true;
	}

	void ScriptingEngine::End(Instance& instance) {
		if (instance.Ended) return;
		instance.Ended = true;
		if (instance.Plugin) instance.Plugin->OnPlayModeExit();   // OnDestroy
		// Nothing keeps a pointer to a script that is going to be unloaded
		if (!m_CurrentScene) return;
		entt::registry& registry = *m_CurrentScene->GetContext().Registry;
		ScriptComponent* component = registry.valid(instance.Entity) ? registry.try_get<ScriptComponent>(instance.Entity) : nullptr;
		if (!component) return;
		for (size_t i = 0; i < component->ScriptPluginInstances.size(); i++) {
			if (component->ScriptPluginInstances[i] != instance.Plugin.get()) continue;
			component->ScriptPluginInstances[i] = nullptr;
			if (i < component->ScriptLoadedStates.size()) component->ScriptLoadedStates[i] = false;
		}
	}

	void ScriptingEngine::UnloadEnded() {
		std::erase_if(m_Instances, [](std::unique_ptr<Instance>& instance) {
			if (!instance->Ended) return false;
			Unload(*instance);
			return true;
		});
	}

	void ScriptingEngine::Unload(Instance& instance) {
		if (instance.Plugin) instance.Plugin->Unload();
		if (instance.LoadedCopy.empty()) return;
		std::error_code ec;
		std::filesystem::remove(instance.LoadedCopy, ec);
		instance.LoadedCopy.clear();
	}

	bool ScriptingEngine::CompileScript(const std::string& scriptPath, std::string& outDLLPath) {
		// Robust pipeline: path resolution, MSVC discovery, per-script temp dirs, status for the UI
		return ScriptBuild::Compile(ScriptBuild::ResolveScriptPath(scriptPath), outDLLPath);
	}

}
