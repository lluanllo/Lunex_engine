#include "stpch.h"
#include "GameOptionsFile.h"

#include <yaml-cpp/yaml.h>

namespace Lunex::GameOptionsFile {

	std::string Write(const Options& options) {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1;
		out << YAML::Key << "Options" << YAML::Value << YAML::BeginMap;
		for (const auto& [path, value] : options) {
			out << YAML::Key << path << YAML::Value;
			if (value.Count == 0) { out << YAML::DoubleQuoted << value.Text; continue; }
			out << YAML::Flow << YAML::BeginSeq;
			for (int i = 0; i < std::min(value.Count, 4); i++) out << value.Numbers[i];
			out << YAML::EndSeq;
		}
		out << YAML::EndMap << YAML::EndMap;
		return out.c_str();
	}

	bool Read(const std::string& text, Options& out, std::string& error) {
		out.clear();
		try {
			const YAML::Node root = YAML::Load(text);
			if (!root.IsMap() || !root["Options"]) { error = "it has no options"; return false; }
			const YAML::Node options = root["Options"];
			if (options.IsNull()) return true;
			if (!options.IsMap()) { error = "it has no options"; return false; }
			for (const auto& entry : options) {
				if (!entry.first.IsScalar()) continue;
				SettingValue value;
				if (entry.second.IsScalar()) value.Text = entry.second.as<std::string>();
				else if (entry.second.IsSequence() && entry.second.size() >= 1 && entry.second.size() <= 4) {
					bool valid = true;
					for (const auto& item : entry.second) {
						const float number = item.IsScalar() ? item.as<float>(std::nanf("")) : std::nanf("");
						valid = valid && std::isfinite(number);
						value.Numbers[value.Count++] = number;
					}
					if (!valid) continue;
				}
				else continue;
				out[entry.first.as<std::string>()] = value;
			}
			return true;
		}
		catch (const std::exception& e) {
			out.clear();
			error = e.what();
			return false;
		}
	}

}
