#pragma once

/**
 * @file ScriptWarnings.h
 * @brief A function of the scripting API that was asked for a change it cannot make says so in the
 * log, once (WarningLog). Queries (Has, Is, Get, Find) do not: they are the way to ask.
 *
 * `function` is its name as a script writes it ("light.SetColor"). Nothing here runs when the call
 * can be made.
 */

#include "ScriptBindings.h"

namespace Lunex::ScriptBindings {

	// About an entity: its name, or that there is none or it was destroyed (then `problem` is not
	// shown). Nothing is said when no scene runs scripts
	void Warn(const char* function, void* handle, const char* problem, const char* detail = nullptr);
	// About anything else (an interface element, a setting, a file)
	void WarnCall(const char* function, const char* problem, const char* detail = nullptr);
	// A new play session: everything may be said again
	void ResetWarnings();

	// The entity a function is going to change; empty after saying that there is none
	inline Entity EntityFor(void* handle, const char* function) {
		Entity entity = EntityOf(handle);
		if (!entity) Warn(function, handle, "does not exist");
		return entity;
	}

	// The component a function is going to change; null after saying that it is missing
	template<typename Component>
	Component* ComponentFor(void* handle, const char* function, const char* problem) {
		Entity entity = EntityOf(handle);
		if (entity && entity.HasComponent<Component>()) return &entity.GetComponent<Component>();
		Warn(function, handle, problem);
		return nullptr;
	}

	// The same for Stop and the like: what does not exist is not playing, so only a live entity
	// without the component is said
	template<typename Component>
	Component* ComponentToStop(void* handle, const char* function, const char* problem) {
		Entity entity = EntityOf(handle);
		if (!entity) return nullptr;
		if (entity.HasComponent<Component>()) return &entity.GetComponent<Component>();
		Warn(function, handle, problem);
		return nullptr;
	}

}
