#pragma once

#include "Core/Core.h"
#include "Core/JobSystem/JobSystem.h"  // ? Added for parallel compilation
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "../../Lunex-ScriptCore/src/LunexScriptingAPI.h"
#include "../../Lunex-ScriptCore/src/ScriptPlugin.h"

#include "ScriptReload.h"

#include <entt.hpp>
#include <unordered_map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lunex {

	class ScriptingEngine {
	public:
		ScriptingEngine();
		~ScriptingEngine();

		// Inicializar el contexto de scripting
		void Initialize(Scene* scene);
		// What scripts ask for is about this engine's scene from here on
		void Bind();

		// Lifecycle del sistema de scripts
		void OnScriptsStart(entt::registry& registry);
		// For a scene that is not playing yet: a worker compiles what changed. False while it has not finished.
		// OnScriptsStart uses what it left (saved again since then: replaced while playing, as any other)
		bool CompileAhead(entt::registry& registry);
		void OnScriptsStop(entt::registry& registry);
		void OnScriptsUpdate(float deltaTime);

		// Editor, while the game runs: the scripts whose library was built again (ScriptBuild) are replaced by their
		// new version, with the values of ScriptReload.h. Returns how many. Never from inside a script
		size_t ReloadRebuilt();

		// The entity is about to be destroyed: its scripts end now (OnDestroy), while it still exists
		void OnEntityDestroyed(entt::entity entity);

		// Compilación de scripts
		bool CompileScript(const std::string& scriptPath, std::string& outDLLPath);

		// Obtener el contexto del engine
		EngineContext* GetEngineContext() { return m_EngineContext.get(); }

		// Scene change requested by a script (LoadScene). Returns true once per request.
		static bool ConsumePendingSceneLoad(std::string& outScenePath);
		static void RequestSceneLoad(const std::string& scenePath);

	private:
		// One running script. They run in the order they started
		struct Instance {
			entt::entity Entity = entt::null;
			size_t Index = 0;                      // its place in the ScriptComponent
			std::string Source;                    // the path the component had
			std::unique_ptr<ScriptPlugin> Plugin;
			std::string LoadedCopy;                // the private DLL copy, deleted once unloaded
			bool Ended = false;                    // OnDestroy ran; unloaded when no script is running
			uint32_t Build = 0;                    // of its library (ScriptBuildStatus::Build)
			ScriptReload::Memory Memory;
		};

		// Compiles (when needed) and starts the scripts of these entities
		void StartScripts(entt::registry& registry, const std::vector<entt::entity>& entities);
		void CompileScripts(entt::registry& registry, const std::vector<entt::entity>& entities);
		// The library of an instance, copied and open; then its Start. `carried`: from its earlier version
		bool Open(Instance& instance, const std::string& dll);
		void Begin(Instance& instance, const ScriptReload::Values* carried = nullptr);
		bool Reload(entt::registry& registry, size_t index);
		// Entities created while playing (spawned, duplicated, loaded): their scripts start at the next update
		void OnScriptAdded(entt::registry& registry, entt::entity entity);
		void StartPending(entt::registry& registry);
		// Still on its entity, with the same script. Keeps what the inspector shows up to date
		bool IsAttached(entt::registry& registry, const Instance& instance) const;
		void End(Instance& instance);
		void UnloadEnded();
		static void Unload(Instance& instance);

	private:
		// Contexto del engine para scripts
		std::unique_ptr<EngineContext> m_EngineContext;

		std::vector<std::unique_ptr<Instance>> m_Instances;
		std::vector<entt::entity> m_Pending;
		std::unordered_map<std::string, std::string> m_CompiledDLLs;   // script -> DLL, this session
		struct Ahead {
			std::vector<std::string> Scripts;
			Ref<std::vector<std::string>> DLLs;   // the workers', until the counter says so (empty: it failed)
			Ref<JobCounter> Pending;
		};
		std::optional<Ahead> m_Ahead;
		bool m_Running = false;

		// Puntero a la scene actual
		Scene* m_CurrentScene = nullptr;
	};

}
