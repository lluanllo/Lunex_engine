#include "stpch.h"
#include "BuildProfile.h"

#include "GameExporter.h"
#include "Scripting/Runtime/GameSettings.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		std::string Trim(const std::string& s) {
			const auto first = s.find_first_not_of(" \t\r\n");
			if (first == std::string::npos) return {};
			const auto last = s.find_last_not_of(" \t\r\n");
			return s.substr(first, last - first + 1);
		}

		template<typename T>
		void Read(const YAML::Node& node, const char* key, T& value) {
			if (node[key]) {
				try { value = node[key].as<T>(); }
				catch (const std::exception&) {}
			}
		}
	}

	const char* BuildConfigurationName(BuildConfiguration configuration) {
		return configuration == BuildConfiguration::Shipping ? "Shipping" : "Development";
	}

	bool BuildConfigurationFromName(const std::string& name, BuildConfiguration& out) {
		const std::string n = Lower(Trim(name));
		if (n == "development" || n == "dev" || n == "0") { out = BuildConfiguration::Development; return true; }
		if (n == "shipping" || n == "ship" || n == "1") { out = BuildConfiguration::Shipping; return true; }
		return false;
	}

	void BuildProfile::Save(YAML::Emitter& out) const {
		out << YAML::BeginMap;
		out << YAML::Key << "Name" << YAML::Value << Name;
		out << YAML::Key << "Platform" << YAML::Value << Platform;
		out << YAML::Key << "Configuration" << YAML::Value << BuildConfigurationName(Configuration);
		out << YAML::Key << "GraphicsApi" << YAML::Value << GraphicsApi;
		out << YAML::Key << "RenderEngine" << YAML::Value << RenderEngine;
		out << YAML::Key << "StartScene" << YAML::Value << StartScene;
		out << YAML::Key << "GameName" << YAML::Value << GameName;
		out << YAML::Key << "OutputDirectory" << YAML::Value << OutputDirectory;
		out << YAML::Key << "Fullscreen" << YAML::Value << Fullscreen;
		out << YAML::Key << "Width" << YAML::Value << Width;
		out << YAML::Key << "Height" << YAML::Value << Height;
		out << YAML::Key << "VSync" << YAML::Value << VSync;
		out << YAML::Key << "FrameRateLimit" << YAML::Value << FrameRateLimit;
		out << YAML::Key << "IncludeCache" << YAML::Value << IncludeCache;
		out << YAML::Key << "KeepImages" << YAML::Value << KeepImages;
		out << YAML::Key << "Overrides" << YAML::Value << YAML::BeginSeq;
		for (const BuildSettingOverride& o : Overrides)
			out << YAML::BeginMap << YAML::Key << "Path" << YAML::Value << o.Path << YAML::Key << "Value" << YAML::Value << o.Value << YAML::EndMap;
		out << YAML::EndSeq;
		out << YAML::Key << "ExcludeFolders" << YAML::Value << YAML::BeginSeq;
		for (const std::string& folder : ExcludeFolders) out << folder;
		out << YAML::EndSeq;
		out << YAML::EndMap;
	}

	void BuildProfile::Load(const YAML::Node& node) {
		if (!node || !node.IsMap()) return;
		Read(node, "Name", Name);
		Read(node, "Platform", Platform);
		std::string configuration;
		Read(node, "Configuration", configuration);
		BuildConfigurationFromName(configuration, Configuration);
		Read(node, "GraphicsApi", GraphicsApi);
		Read(node, "RenderEngine", RenderEngine);
		Read(node, "StartScene", StartScene);
		Read(node, "GameName", GameName);
		Read(node, "OutputDirectory", OutputDirectory);
		Read(node, "Fullscreen", Fullscreen);
		Read(node, "Width", Width);
		Read(node, "Height", Height);
		Read(node, "VSync", VSync);
		Read(node, "FrameRateLimit", FrameRateLimit);
		Read(node, "IncludeCache", IncludeCache);
		Read(node, "KeepImages", KeepImages);
		if (const YAML::Node overrides = node["Overrides"]; overrides && overrides.IsSequence()) {
			Overrides.clear();
			for (const YAML::Node& o : overrides) {
				BuildSettingOverride entry;
				Read(o, "Path", entry.Path);
				Read(o, "Value", entry.Value);
				if (!entry.Path.empty()) Overrides.push_back(entry);
			}
		}
		if (const YAML::Node folders = node["ExcludeFolders"]; folders && folders.IsSequence()) {
			ExcludeFolders.clear();
			for (const YAML::Node& f : folders) {
				try { const std::string folder = f.as<std::string>(); if (!folder.empty()) ExcludeFolders.push_back(folder); }
				catch (const std::exception&) {}
			}
		}
		if (GraphicsApi != "OpenGL") GraphicsApi = "Vulkan";
		FrameRateLimit = std::max(0, FrameRateLimit);
		VSync = std::clamp(VSync, -1, 1);
	}

	// ------------------------------------------------------------------------
	// Profiles of a project
	// ------------------------------------------------------------------------

	namespace BuildProfiles {

		BuildProfile* List::Find(const std::string& name) {
			for (BuildProfile& p : Profiles) if (p.Name == name) return &p;
			const std::string lower = Lower(name);
			for (BuildProfile& p : Profiles) if (Lower(p.Name) == lower) return &p;
			return nullptr;
		}

		const BuildProfile* List::Find(const std::string& name) const {
			return const_cast<List*>(this)->Find(name);
		}

		fs::path FileFor(const fs::path& projectFile) {
			return projectFile.parent_path() / "BuildProfiles.yaml";
		}

		List Defaults() {
			List list;
			BuildProfile development;
			development.Name = "Development";
			BuildProfile shipping;
			shipping.Name = "Shipping";
			shipping.Configuration = BuildConfiguration::Shipping;
			shipping.Fullscreen = true;
			list.Profiles = { development, shipping };
			list.Selected = development.Name;
			return list;
		}

		List Load(const fs::path& projectFile) {
			const fs::path file = FileFor(projectFile);
			std::error_code ec;
			if (!fs::exists(file, ec)) return Defaults();
			List list;
			try {
				const YAML::Node root = YAML::LoadFile(file.string())["BuildProfiles"];
				if (root) {
					Read(root, "Selected", list.Selected);
					if (const YAML::Node profiles = root["Profiles"]; profiles && profiles.IsSequence())
						for (const YAML::Node& node : profiles) {
							BuildProfile profile;
							profile.Load(node);
							if (!profile.Name.empty() && !list.Find(profile.Name)) list.Profiles.push_back(profile);
						}
				}
			}
			catch (const std::exception& e) {
				LNX_LOG_WARN("Build profiles: could not read {0} ({1})", file.string(), e.what());
				return Defaults();
			}
			if (list.Profiles.empty()) return Defaults();
			if (!list.Find(list.Selected)) list.Selected = list.Profiles.front().Name;
			return list;
		}

		bool Save(const fs::path& projectFile, const List& list) {
			YAML::Emitter out;
			out << YAML::BeginMap << YAML::Key << "BuildProfiles" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Selected" << YAML::Value << list.Selected;
			out << YAML::Key << "Profiles" << YAML::Value << YAML::BeginSeq;
			for (const BuildProfile& profile : list.Profiles) profile.Save(out);
			out << YAML::EndSeq << YAML::EndMap << YAML::EndMap;
			std::ofstream file(FileFor(projectFile), std::ios::binary | std::ios::trunc);
			if (!file) return false;
			file << out.c_str() << "\n";
			return static_cast<bool>(file);
		}

		fs::path DefaultOutput(const fs::path& projectFile, const std::string& game, const std::string& profile) {
			std::string name = GameExporter::SafeFileName(game.empty() ? "Game" : game);
			if (name.empty()) name = "Game";
			const std::string suffix = GameExporter::SafeFileName(profile);
			return projectFile.parent_path().parent_path() / (name + "-" + (suffix.empty() ? "Build" : suffix));
		}

		SettingValue ParseValue(const std::string& text) {
			SettingValue value;
			std::vector<std::string> tokens;
			std::string token;
			for (char c : text) {
				if (c == ' ' || c == '\t' || c == ',' || c == ';') {
					if (!token.empty()) tokens.push_back(token);
					token.clear();
				}
				else token += c;
			}
			if (!token.empty()) tokens.push_back(token);
			bool numbers = !tokens.empty() && tokens.size() <= 4;
			for (size_t i = 0; numbers && i < tokens.size(); ++i) {
				const std::string t = Lower(tokens[i]);
				float number = 0.0f;
				if (t == "true" || t == "on" || t == "yes") number = 1.0f;
				else if (t == "false" || t == "off" || t == "no") number = 0.0f;
				else {
					char* end = nullptr;
					number = std::strtof(t.c_str(), &end);
					if (end == t.c_str() || *end != '\0') { numbers = false; break; }
				}
				value.Numbers[i] = number;
			}
			if (numbers) value.Count = static_cast<int>(tokens.size());
			else value.Text = Trim(text);
			return value;
		}

		int ApplyOverrides(const std::vector<BuildSettingOverride>& overrides, std::vector<std::string>* failed) {
			int applied = 0;
			for (const BuildSettingOverride& o : overrides) {
				const std::string path = Trim(o.Path);
				if (path.empty()) continue;
				const SettingValue value = ParseValue(o.Value);
				bool done = GameSettings::Set(path, value);
				if (!done && value.Count > 0) {
					// A text option that reads like a number
					SettingValue text;
					text.Text = Trim(o.Value);
					done = GameSettings::Set(path, text);
				}
				if (done) ++applied;
				else if (failed) failed->push_back(path);
			}
			return applied;
		}

	}

	// ------------------------------------------------------------------------
	// The running build
	// ------------------------------------------------------------------------

	namespace GameBuild {

		namespace {
			struct State {
				bool Game = false;
				BuildProfile Profile;
			};
			State& Get() { static State state; return state; }
		}

		void SetGame(const BuildProfile& profile) {
			Get().Game = true;
			Get().Profile = profile;
		}

		bool IsGame() { return Get().Game; }
		bool IsShipping() { return Get().Game && Get().Profile.IsShipping(); }

		std::string ConfigurationName() {
			return Get().Game ? BuildConfigurationName(Get().Profile.Configuration) : "Editor";
		}

		const BuildProfile& Profile() { return Get().Profile; }

	}

}
