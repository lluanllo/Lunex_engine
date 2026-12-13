#include "stpch.h"
#include "ProjectSettings.h"

#include <yaml-cpp/yaml.h>

#include <map>
#include <vector>

namespace Lunex::ProjectSettings {

	namespace {
		struct State {
			std::vector<SettingsSection> Sections;     // in registration order (stable files)
			std::map<std::string, YAML::Node> Loaded;  // every section of the open project, as read
		};

		State& Get() { static State state; return state; }

		YAML::Node LoadedNode(const std::string& key) {
			auto& loaded = Get().Loaded;
			auto it = loaded.find(key);
			return it != loaded.end() ? it->second : YAML::Node();
		}
	}

	void Register(SettingsSection section) {
		auto& sections = Get().Sections;
		section.Load(LoadedNode(section.GetKey()));
		for (SettingsSection& existing : sections)
			if (existing.GetKey() == section.GetKey()) { existing = std::move(section); return; }
		sections.push_back(std::move(section));
	}

	const SettingsSection* Find(const std::string& key) {
		for (const SettingsSection& section : Get().Sections)
			if (section.GetKey() == key) return &section;
		return nullptr;
	}

	void Save(YAML::Emitter& out) {
		const State& state = Get();
		std::set<std::string> written;
		for (const SettingsSection& section : state.Sections) {
			out << YAML::Key << section.GetKey() << YAML::Value;
			section.Save(out);
			written.insert(section.GetKey());
		}
		// Sections of systems that are not here: back as they came
		for (const auto& [key, node] : state.Loaded)
			if (!written.count(key)) out << YAML::Key << key << YAML::Value << node;
	}

	void Load(const YAML::Node& project, const std::set<std::string>& reserved) {
		State& state = Get();
		state.Loaded.clear();
		if (project && project.IsMap())
			for (const auto& entry : project) {
				const std::string key = entry.first.as<std::string>();
				if (!reserved.count(key)) state.Loaded[key] = YAML::Clone(entry.second);
			}
		for (const SettingsSection& section : state.Sections) section.Load(LoadedNode(section.GetKey()));
	}

	void LoadDefaults() {
		Load(YAML::Node(), {});
	}

}
