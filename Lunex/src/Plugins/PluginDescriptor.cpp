#include "stpch.h"
#include "PluginDescriptor.h"

#include <yaml-cpp/yaml.h>

namespace Lunex::Plugins {

	bool ParseDescriptor(const std::string& text, const std::filesystem::path& file, PluginInfo& out, std::string& error) {
		try {
			YAML::Node root = YAML::Load(text);
			YAML::Node p = root["Plugin"];
			if (!p) { error = "no Plugin section"; return false; }
			out = {};
			out.Descriptor = file;
			out.Folder = file.parent_path();
			out.Name = p["Name"] ? p["Name"].as<std::string>() : file.stem().string();
			out.Version = p["Version"] ? p["Version"].as<std::string>() : "1.0";
			out.Description = p["Description"] ? p["Description"].as<std::string>() : "";
			out.Author = p["Author"] ? p["Author"].as<std::string>() : "";
			out.Enabled = p["Enabled"] ? p["Enabled"].as<bool>() : true;
			out.EditorOnly = p["EditorOnly"] ? p["EditorOnly"].as<bool>() : false;
			out.Module = out.Folder / (p["Module"] ? p["Module"].as<std::string>() : out.Name + ".cpp");
			return true;
		}
		catch (const std::exception& e) {
			error = e.what();
			return false;
		}
	}

	bool SetDescriptorEnabled(std::string& text, bool enabled) {
		try {
			YAML::Node root = YAML::Load(text);
			root["Plugin"]["Enabled"] = enabled;
			YAML::Emitter out;
			out << root;
			text = std::string(out.c_str()) + "\n";
			return true;
		}
		catch (const std::exception&) { return false; }
	}

}
