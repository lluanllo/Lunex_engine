#pragma once

/**
 * @file ScriptReload.h
 * @brief What passes from a running script to its new version when it was compiled again during
 * Play (ScriptingEngine::ReloadRebuilt): values by name, never pointers of the old library.
 *
 * - A public variable (RegisterVar) passes only when the game or the inspector changed it after
 *   Start: an untouched one takes the value the new code gives it, so tuning a number works.
 * - A kept variable (KeepVar) always passes.
 */

#include "ScriptReflection.h"

#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace Lunex::ScriptReload {

	// In the order of ScriptFieldType
	using Value = std::variant<float, int, bool, glm::vec2, glm::vec3, std::string>;
	using Values = std::unordered_map<std::string, Value>;

	// A variable inside a loaded script
	struct Variable {
		std::string Name;
		ScriptFieldType Type = ScriptFieldType::Float;
		void* Data = nullptr;
	};

	// What a running instance remembers for its next reload
	struct Memory {
		Values AtStart;                              // the public variables when Start returned
		std::unordered_set<std::string> Changed;     // public variables that already came from an earlier version
		std::vector<Variable> Kept;                  // KeepVar
	};

	Value Read(const Variable& variable);
	// False, and nothing is written, when the variable is of another type now
	bool Write(const Variable& variable, const Value& value);
	Values ReadAll(const std::vector<Variable>& variables);

	// The values the next version starts with. `changed` receives the names of the public ones among them
	Values Carry(const std::vector<Variable>& publicVariables, const Memory& memory, std::unordered_set<std::string>& changed);

}
