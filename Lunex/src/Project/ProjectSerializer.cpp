#include "stpch.h"
#include "ProjectSerializer.h"

#include "Settings/ProjectSettings.h"
#include "Log/Log.h"

#include <fstream>
#include <yaml-cpp/yaml.h>

namespace Lunex {

	namespace {
		// Keys of the project itself; every other key of the Project map is a settings section
		const std::set<std::string> kProjectKeys = { "Name", "Version", "StartScene", "AssetDirectory", "ScriptModulePath", "Settings", "InputBindings" };
	}

	ProjectSerializer::ProjectSerializer(Ref<Project> project)
		: m_Project(project)
	{
	}

	std::string ProjectSerializer::SerializeToString() const {
		const auto& config = m_Project->m_Config;
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Project" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "Name" << YAML::Value << config.Name;
		out << YAML::Key << "Version" << YAML::Value << config.Version;
		out << YAML::Key << "StartScene" << YAML::Value << config.StartScene.string();
		out << YAML::Key << "AssetDirectory" << YAML::Value << config.AssetDirectory.string();
		out << YAML::Key << "ScriptModulePath" << YAML::Value << config.ScriptModulePath.string();

		out << YAML::Key << "Settings" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "Width" << YAML::Value << config.Width;
		out << YAML::Key << "Height" << YAML::Value << config.Height;
		out << YAML::Key << "VSync" << YAML::Value << config.VSync;
		out << YAML::Key << "RenderEngine" << YAML::Value << config.RenderEngine;
		out << YAML::EndMap;

		out << YAML::Key << "InputBindings" << YAML::Value << YAML::BeginSeq;
		for (const auto& binding : config.InputBindings) {
			out << YAML::BeginMap;
			out << YAML::Key << "Key" << YAML::Value << binding.KeyCode;
			out << YAML::Key << "Modifiers" << YAML::Value << binding.Modifiers;
			out << YAML::Key << "Action" << YAML::Value << binding.ActionName;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;

		ProjectSettings::Save(out);
		out << YAML::EndMap;
		out << YAML::EndMap;
		return out.c_str();
	}

	bool ProjectSerializer::Serialize(const std::filesystem::path& filepath) {
		std::ofstream fout(filepath);
		if (!fout) {
			LNX_LOG_ERROR("Cannot write the project file {0}", filepath.string());
			return false;
		}
		fout << SerializeToString();
		LNX_LOG_INFO("Project saved: {0}", filepath.string());
		return true;
	}

	bool ProjectSerializer::Deserialize(const std::filesystem::path& filepath) {
		YAML::Node data;
		try {
			data = YAML::LoadFile(filepath.string());
		}
		catch (const YAML::Exception& e) {
			LNX_LOG_ERROR("Failed to load project file '{0}'\n     {1}", filepath.string(), e.what());
			return false;
		}

		const YAML::Node projectNode = data["Project"];
		if (!projectNode) return false;

		ProjectConfig& config = m_Project->m_Config;
		config.Name = projectNode["Name"].as<std::string>();
		config.Version = projectNode["Version"] ? projectNode["Version"].as<uint32_t>() : 1;
		config.StartScene = projectNode["StartScene"].as<std::string>();
		config.AssetDirectory = projectNode["AssetDirectory"].as<std::string>();
		if (projectNode["ScriptModulePath"])
			config.ScriptModulePath = projectNode["ScriptModulePath"].as<std::string>();

		if (const YAML::Node settings = projectNode["Settings"]) {
			config.Width = settings["Width"].as<uint32_t>(config.Width);
			config.Height = settings["Height"].as<uint32_t>(config.Height);
			config.VSync = settings["VSync"].as<bool>(config.VSync);
			config.RenderEngine = settings["RenderEngine"].as<std::string>("Rasterizer");
		}

		if (const YAML::Node inputBindings = projectNode["InputBindings"]) {
			config.InputBindings.clear();
			for (const auto& bindingNode : inputBindings) {
				InputBindingEntry entry;
				entry.KeyCode = bindingNode["Key"].as<int>();
				entry.Modifiers = bindingNode["Modifiers"].as<int>();
				entry.ActionName = bindingNode["Action"].as<std::string>();
				config.InputBindings.push_back(entry);
			}
		}

		// Render, physics, editor preferences...: each system's section
		ProjectSettings::Load(projectNode, kProjectKeys);

		LNX_LOG_INFO("Project loaded: {0}", config.Name);
		return true;
	}
}
