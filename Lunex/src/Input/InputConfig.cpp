#include "stpch.h"
#include "InputConfig.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>
#include <fstream>

namespace Lunex {

	bool InputConfig::Save(const KeyMap& keyMap, const std::set<std::string>& unbound, const std::filesystem::path& filepath) {
		try {
			YAML::Emitter out;
			out << YAML::BeginMap;
			out << YAML::Key << "version" << YAML::Value << 1;
			out << YAML::Key << "profile" << YAML::Value << "Default";

			out << YAML::Key << "bindings" << YAML::Value << YAML::BeginSeq;
			for (const KeyBinding& binding : keyMap.GetAllBindings()) {
				out << YAML::BeginMap;
				out << YAML::Key << "key" << YAML::Value << static_cast<int>(binding.Key);
				out << YAML::Key << "modifiers" << YAML::Value << static_cast<int>(binding.Modifiers);
				out << YAML::Key << "action" << YAML::Value << binding.ActionName;
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;

			// Sorted (std::set): saved files stay stable
			if (!unbound.empty()) {
				out << YAML::Key << "unbound" << YAML::Value << YAML::BeginSeq;
				for (const std::string& action : unbound) out << action;
				out << YAML::EndSeq;
			}
			out << YAML::EndMap;

			std::ofstream file(filepath);
			if (!file.is_open()) {
				LNX_LOG_ERROR("Failed to open file for writing: {0}", filepath.string());
				return false;
			}
			file << out.c_str();
			return true;
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Failed to save input config: {0}", e.what());
			return false;
		}
	}

	bool InputConfig::Load(InputBindingsFile& file, const std::filesystem::path& filepath) {
		try {
			if (!std::filesystem::exists(filepath)) {
				LNX_LOG_WARN("Input config file not found: {0}", filepath.string());
				return false;
			}

			YAML::Node data = YAML::LoadFile(filepath.string());
			if (!data["bindings"]) {
				LNX_LOG_ERROR("Invalid input config: missing 'bindings' key");
				return false;
			}

			file.Bindings.Clear();
			file.Unbound.clear();
			for (const auto& node : data["bindings"]) {
				if (!node["key"] || !node["action"]) {
					LNX_LOG_WARN("Skipping invalid binding entry");
					continue;
				}
				const int key = node["key"].as<int>();
				const int modifiers = node["modifiers"] ? node["modifiers"].as<int>() : 0;
				file.Bindings.Bind(static_cast<KeyCode>(key), static_cast<uint8_t>(modifiers), node["action"].as<std::string>());
			}
			if (data["unbound"])
				for (const auto& node : data["unbound"]) file.Unbound.insert(node.as<std::string>());
			return true;
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Failed to load input config: {0}", e.what());
			return false;
		}
	}

	std::filesystem::path InputConfig::GetEditorConfigPath() {
		// Next to the editor, version-controlled with sensible defaults; shared by every project
		return "assets/InputConfigs/EditorInputBindings.yaml";
	}

} // namespace Lunex
