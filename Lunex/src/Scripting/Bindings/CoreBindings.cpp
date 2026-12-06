#include "stpch.h"
#include "ScriptBindings.h"
#include "Scripting/ScriptingEngine.h"
#include <GLFW/glfw3.h>
#include <cstring>

// Logging, time, creating and destroying entities, finding them, scene changes and the
// values the inspector sets on the public variables of a script

namespace Lunex::ScriptBindings {

	void BindCore(EngineContext& context) {
		// === LOGGING ===
		context.LogInfo = [](const char* message) {
			LNX_LOG_INFO("[Script] {0}", message);
		};

		context.LogWarning = [](const char* message) {
			LNX_LOG_WARN("[Script] {0}", message);
		};

		context.LogError = [](const char* message) {
			LNX_LOG_ERROR("[Script] {0}", message);
		};

		// === TIME ===
		context.GetDeltaTime = []() -> float {
			return State().DeltaTime;
		};

		context.GetTime = []() -> float {
			return (float)glfwGetTime();
		};

		// === ENTITY MANAGEMENT ===
		context.CreateEntity = [](const char* name) -> void* {
			if (!CurrentScene()) return nullptr;
			Entity newEntity = CurrentScene()->CreateEntity(name);
			auto entityHandle = (entt::entity)newEntity;
			return reinterpret_cast<void*>(static_cast<uintptr_t>(entityHandle));
		};

		context.DestroyEntity = [](void* entity) {
			Entity ent = EntityOf(entity);
			if (!ent) return;
			CurrentScene()->DestroyEntity(ent);
		};

		// === SCENE ACCESS ===
		context.FindEntityByName = [](const char* name) -> void* {
			if (!name || !CurrentScene()) return nullptr;
			auto view = CurrentScene()->GetAllEntitiesWith<TagComponent>();
			for (auto e : view) {
				Entity ent{ e, CurrentScene() };
				if (ent.GetComponent<TagComponent>().Tag == name) {
					return reinterpret_cast<void*>(static_cast<uintptr_t>(e));
				}
			}
			return nullptr;
		};

		// === INSPECTOR OVERRIDES FOR PUBLIC VARIABLES ===
		context.GetFieldOverride = [](void* entity, const char* name, int type, float* outNumbers,
			char* outString, int outStringSize) -> bool {
			Entity ent = EntityOf(entity);
			if (!ent || !name) return false;
			if (!ent.HasComponent<ScriptComponent>()) return false;
			auto& sc = ent.GetComponent<ScriptComponent>();
			if (State().LoadingScript >= sc.FieldOverrides.size()) return false;
			auto& overrides = sc.FieldOverrides[State().LoadingScript];
			auto it = overrides.find(name);
			if (it == overrides.end() || static_cast<int>(it->second.Type) != type) return false;
			for (int i = 0; i < 4; i++) outNumbers[i] = it->second.Number[i];
			if (outString && outStringSize > 0) {
				strncpy_s(outString, static_cast<size_t>(outStringSize), it->second.String.c_str(), _TRUNCATE);
			}
			return true;
		};

		context.RequestLoadScene = [](const char* scenePath) {
			if (!scenePath) return;
			ScriptingEngine::RequestSceneLoad(scenePath);
		};

	}

}
