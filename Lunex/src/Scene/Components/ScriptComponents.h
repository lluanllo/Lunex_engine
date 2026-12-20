#pragma once

/**
 * @file ScriptComponents.h
 * @brief Behaviour attached to entities: native scripts, C++ scripts and blueprints.
 */

#include "Scripting/ScriptReflection.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class ScriptableEntity;

	struct NativeScriptComponent {
		ScriptableEntity* Instance = nullptr;

		ScriptableEntity* (*InstantiateScript)();
		void (*DestroyScript)(NativeScriptComponent*);

		template<typename T>
		void Bind() {
			InstantiateScript = []() { return static_cast<ScriptableEntity*>(new T()); };
			DestroyScript = [](NativeScriptComponent* nsc) { delete nsc->Instance; nsc->Instance = nullptr; };
		}
	};

	// C++ Script Component - integración con sistema de scripting dinámico
	// SOPORTA MÚLTIPLES SCRIPTS POR ENTIDAD
	struct ScriptComponent {
		// Lista de scripts asociados a esta entidad
		std::vector<std::string> ScriptPaths;          // Rutas relativas a scripts .cpp
		std::vector<std::string> CompiledDLLPaths;     // Rutas a DLLs compiladas
		std::vector<bool> ScriptLoadedStates;          // Estado de carga de cada script
		
		bool AutoCompile = true;         // Auto-compilar al entrar en Play mode

		
		// Public variable values edited in the inspector (one map per script, name -> value)
		std::vector<std::unordered_map<std::string, ScriptFieldValue>> FieldOverrides;

		// Runtime data (no serializar) - un plugin por script
		std::vector<void*> ScriptPluginInstances;  // Punteros a ScriptPlugin*
		
		ScriptComponent() = default;
		
		ScriptComponent(const ScriptComponent& other)
			: ScriptPaths(other.ScriptPaths)
			, CompiledDLLPaths(other.CompiledDLLPaths)
			, ScriptLoadedStates(other.ScriptPaths.size(), false)
			, AutoCompile(other.AutoCompile)
			, FieldOverrides(other.FieldOverrides)
			, ScriptPluginInstances(other.ScriptPaths.size(), nullptr)
		{
		}
		
		ScriptComponent(const std::string& scriptPath)
			: AutoCompile(true)
		{
			AddScript(scriptPath);
		}
		
		~ScriptComponent() {
			// Cleanup manejado por Scene
		}
		
		// ===== API PARA GESTIÓN DE SCRIPTS =====
		
		void AddScript(const std::string& scriptPath) {
			ScriptPaths.push_back(scriptPath);
			CompiledDLLPaths.push_back("");
			ScriptLoadedStates.push_back(false);
			ScriptPluginInstances.push_back(nullptr);
			FieldOverrides.emplace_back();
		}
		
		void RemoveScript(size_t index) {
			if (index < ScriptPaths.size()) {
				ScriptPaths.erase(ScriptPaths.begin() + index);
				CompiledDLLPaths.erase(CompiledDLLPaths.begin() + index);
				ScriptLoadedStates.erase(ScriptLoadedStates.begin() + index);
				ScriptPluginInstances.erase(ScriptPluginInstances.begin() + index);
				if (index < FieldOverrides.size())
					FieldOverrides.erase(FieldOverrides.begin() + index);
			}
		}
		
		size_t GetScriptCount() const {
			return ScriptPaths.size();
		}
		
		bool IsScriptLoaded(size_t index) const {
			return index < ScriptLoadedStates.size() && ScriptLoadedStates[index];
		}
		
		const std::string& GetScriptPath(size_t index) const {
			static std::string empty;
			return (index < ScriptPaths.size()) ? ScriptPaths[index] : empty;
		}
		
		// Compatibilidad con código legacy (usa el primer script)
		std::string GetLegacyScriptPath() const {
			return ScriptPaths.empty() ? "" : ScriptPaths[0];
		}
		
		void SetLegacyScriptPath(const std::string& path) {
			if (ScriptPaths.empty()) {
				AddScript(path);
			} else {
				ScriptPaths[0] = path;
				ScriptLoadedStates[0] = false;
			}
		}
	};

	// ========================================================================
	// BLUEPRINT (visual scripting)
	// ========================================================================

	// Runs a .lublueprint node graph on this entity in Play mode (BlueprintSystem)
	struct BlueprintComponent {
		std::string BlueprintPath;                 // relative to the asset directory when possible
		std::map<std::string, std::string> Values; // exposed variables changed on this entity
		std::shared_ptr<void> Runtime;             // Blueprint::Instance (not serialized, not copied)

		BlueprintComponent() = default;
		BlueprintComponent(const BlueprintComponent& other) : BlueprintPath(other.BlueprintPath), Values(other.Values) {}
		BlueprintComponent& operator=(const BlueprintComponent& other) { BlueprintPath = other.BlueprintPath; Values = other.Values; Runtime.reset(); return *this; }
		// (entt moves components when another one is removed: what is running stays with it)
		BlueprintComponent(BlueprintComponent&&) = default;
		BlueprintComponent& operator=(BlueprintComponent&&) = default;
	};

}
