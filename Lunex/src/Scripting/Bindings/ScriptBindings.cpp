#include "stpch.h"
#include "ScriptBindings.h"

#include <cstring>
#include <string>
#include <unordered_map>

namespace Lunex::ScriptBindings {

	Runtime& State() {
		static Runtime runtime;
		return runtime;
	}

	Entity EntityOf(void* handle) {
		Scene* scene = CurrentScene();
		if (!handle || !scene) return {};
		Entity entity{ static_cast<entt::entity>(reinterpret_cast<uintptr_t>(handle) - 1), scene };
		return scene->IsEntityValid(entity) ? entity : Entity{};
	}

	void* HandleOf(entt::entity entity) {
		return reinterpret_cast<void*>(static_cast<uintptr_t>(entity) + 1);
	}

	namespace {
		std::unordered_map<std::string, const void*>& Services() {
			static std::unordered_map<std::string, const void*> services;
			return services;
		}
	}

	void RegisterService(const char* name, const void* table) { Services()[name] = table; }
	void UnregisterService(const char* name) { Services().erase(name); }

	const void* FindService(const char* name) {
		if (!name) return nullptr;
		auto it = Services().find(name);
		return it != Services().end() ? it->second : nullptr;
	}

	int CopyText(const std::string& text, char* out, int size) {
		if (out && size > 0) strncpy_s(out, static_cast<size_t>(size), text.c_str(), _TRUNCATE);
		return static_cast<int>(text.size());
	}

}
