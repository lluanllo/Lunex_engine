#include "stpch.h"
#include "ScriptReload.h"

namespace Lunex::ScriptReload {

	Value Read(const Variable& v) {
		switch (v.Type) {
			case ScriptFieldType::Float: return *static_cast<const float*>(v.Data);
			case ScriptFieldType::Int: return *static_cast<const int*>(v.Data);
			case ScriptFieldType::Bool: return *static_cast<const bool*>(v.Data);
			case ScriptFieldType::Vec2: { const float* f = static_cast<const float*>(v.Data); return glm::vec2(f[0], f[1]); }
			case ScriptFieldType::Vec3: { const float* f = static_cast<const float*>(v.Data); return glm::vec3(f[0], f[1], f[2]); }
			case ScriptFieldType::String: return *static_cast<const std::string*>(v.Data);
		}
		return 0.0f;
	}

	bool Write(const Variable& v, const Value& value) {
		if (!v.Data || value.index() != static_cast<size_t>(v.Type)) return false;
		std::visit([&](const auto& x) {
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T, glm::vec2> || std::is_same_v<T, glm::vec3>) {
				float* f = static_cast<float*>(v.Data);
				for (int i = 0; i < T::length(); i++) f[i] = x[i];
			}
			else *static_cast<T*>(v.Data) = x;
		}, value);
		return true;
	}

	Values ReadAll(const std::vector<Variable>& variables) {
		Values out;
		for (const Variable& v : variables)
			if (v.Data) out[v.Name] = Read(v);
		return out;
	}

	Values Carry(const std::vector<Variable>& publicVariables, const Memory& memory, std::unordered_set<std::string>& changed) {
		Values out = ReadAll(memory.Kept);
		for (auto& [name, now] : ReadAll(publicVariables)) {
			const auto start = memory.AtStart.find(name);
			if (!memory.Changed.count(name) && start != memory.AtStart.end() && now == start->second) continue;
			changed.insert(name);
			out[name] = now;
		}
		return out;
	}

}
