#include "stpch.h"
#include "GameExporter.h"

#include "Scripting/ScriptBuild.h"
#include "Nature/Looks.h"
#include "Nature/NatureAsset.h"
#include "Scene/Components/HairAsset.h"
#include "Plugins/PluginManager.h"
#include "Renderer/Textures/TextureDiskCache.h"
#include "Resources/Mesh/ModelCache.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstring>
#include <optional>
#include <deque>
#include <fstream>
#include <map>
#include <random>
#include <set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Lunex::GameExporter {

	namespace fs = std::filesystem;

	namespace {
		constexpr uint64_t kMaxExternalFolder = 512ull << 20;   // a folder outside the project, whole, up to this
		constexpr uint64_t kMaxScannedText = 64ull << 20;

		const char* Configuration() {
#if defined(LN_DEBUG)
			return "Debug";
#elif defined(LN_DIST)
			return "Dist";
#else
			return "Release";
#endif
		}

		fs::path ExecutableDir() {
#ifdef _WIN32
			wchar_t buffer[MAX_PATH];
			const DWORD n = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
			if (n > 0) return fs::path(std::wstring(buffer, n)).parent_path();
#endif
			return fs::current_path();
		}

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		std::string Key(const fs::path& path) {
			std::error_code ec;
			fs::path absolute = fs::absolute(path, ec).lexically_normal();
			return Lower(absolute.generic_string());
		}

		bool IsUnder(const fs::path& file, const fs::path& folder) {
			const std::string f = Key(file), d = Key(folder);
			return f.size() > d.size() && f.compare(0, d.size(), d) == 0 && (f[d.size()] == '/' || d.back() == '/');
		}

		bool ReadText(const fs::path& path, std::string& text) {
			std::error_code ec;
			const uint64_t size = fs::file_size(path, ec);
			if (ec || size > kMaxScannedText) return false;
			std::ifstream in(path, std::ios::binary);
			if (!in) return false;
			text.assign(static_cast<size_t>(size), '\0');
			if (size) in.read(text.data(), static_cast<std::streamsize>(size));
			return AssetPack::IsTextFile(path, text);
		}

		// Sources, build files and editor leftovers stay out of the game
		bool SkipAsset(const fs::path& relative, bool directory) {
			static const std::set<std::string> skippedFolders = { "bin-int", "loaded", ".vs", ".git", "__pycache__" };
			static const std::set<std::string> skippedFiles = {
				".cpp", ".c", ".cc", ".h", ".hpp", ".inl", ".exp", ".lib", ".pdb", ".ilk", ".idb", ".iobj", ".ipdb",
				".bat", ".tmp", ".log"
			};
			const std::string name = Lower(relative.filename().string());
			if (directory) return skippedFolders.count(name) != 0;
			if (skippedFiles.count(Lower(relative.extension().string()))) return true;
			// Script DLLs of other build configurations
			const std::vector<fs::path> parts(relative.begin(), relative.end());
			for (size_t i = 0; i + 1 < parts.size(); ++i) {
				if (Lower(parts[i].string()) != "bin") continue;
				const std::string config = parts[i + 1].string();
				if ((config == "Debug" || config == "Release" || config == "Dist") && config != Configuration()) return true;
			}
			return false;
		}

		uint64_t FolderSize(const fs::path& folder, uint64_t limit) {
			uint64_t total = 0;
			std::error_code ec;
			for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
				if (it->is_regular_file(ec)) total += it->file_size(ec);
				if (total > limit) break;
			}
			return total;
		}

		// "ScriptPath: <path>" of the scenes and prefabs
		std::vector<std::string> ScriptPathsIn(const std::string& text) {
			std::vector<std::string> paths;
			const std::string key = "ScriptPath:";
			for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + key.size())) {
				size_t start = at + key.size();
				size_t end = text.find_first_of("\r\n", start);
				std::string value = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
				const auto first = value.find_first_not_of(" \t");
				if (first == std::string::npos) continue;
				value = value.substr(first);
				while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.pop_back();
				if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
					value = value.substr(1, value.size() - 2);
				std::string unescaped;
				for (size_t c = 0; c < value.size(); ++c) {
					unescaped += value[c];
					if (value[c] == '\\' && c + 1 < value.size() && value[c + 1] == '\\') ++c;
				}
				if (!unescaped.empty()) paths.push_back(unescaped);
			}
			return paths;
		}

		// "assets/..." written relative to the engine's working folder
		std::vector<std::string> EngineRelativePaths(const std::string& text) {
			std::vector<std::string> paths;
			for (size_t at = text.find("assets"); at != std::string::npos; at = text.find("assets", at + 6)) {
				if (at + 7 >= text.size() || (text[at + 6] != '/' && text[at + 6] != '\\')) continue;
				if (at > 0) {
					const char before = text[at - 1];
					if (std::isalnum(static_cast<unsigned char>(before)) || before == '/' || before == '\\' || before == '_' || before == '.') continue;
				}
				size_t end = at;
				while (end < text.size() && std::strchr("\"'\n\r\t,]}|<>*?", text[end]) == nullptr) ++end;
				std::string path = text.substr(at, end - at);
				while (!path.empty() && path.back() == ' ') path.pop_back();
				paths.push_back(path);
			}
			return paths;
		}

		struct Collection {
			struct Mount { std::string Name; fs::path Source; };
			std::vector<Mount> Mounts;
			std::vector<fs::path> Files;            // in the order they were found
			std::vector<size_t> FileMounts;
			std::set<std::string> Known;
			std::deque<size_t> ToScan;
			std::map<size_t, std::string> Instead;  // by file: what goes in its place

			size_t AddMount(const std::string& name, const fs::path& source) {
				Mounts.push_back({ name, fs::absolute(source).lexically_normal() });
				return Mounts.size() - 1;
			}

			bool Add(size_t mount, const fs::path& file) {
				if (!Known.insert(Key(file)).second) return false;
				Files.push_back(fs::absolute(file).lexically_normal());
				FileMounts.push_back(mount);
				ToScan.push_back(Files.size() - 1);
				return true;
			}

			// The deepest mount holding the file
			std::optional<size_t> MountOf(const fs::path& file) const {
				std::optional<size_t> best;
				for (size_t i = 0; i < Mounts.size(); ++i)
					if (IsUnder(file, Mounts[i].Source) && (!best || Mounts[i].Source.native().size() > Mounts[*best].Source.native().size())) best = i;
				return best;
			}
		};

		bool IsModelFile(const fs::path& path) {
			static const std::set<std::string> formats = {
				".fbx", ".obj", ".gltf", ".glb", ".dae", ".3ds", ".blend", ".max", ".ma", ".mb", ".c4d", ".usd", ".usda",
				".usdc", ".usdz", ".ply", ".stl", ".x", ".lwo", ".ms3d", ".md5mesh", ".ase", ".ifc", ".3mf", ".x3d"
			};
			return formats.count(Lower(path.extension().string())) != 0;
		}

		// Model files of the asset folder that no text of the project names (scenes, mesh assets, prefabs,
		// materials, scripts...): copies in other formats or axes and the files of the modelling tools. They are
		// usually the biggest files of a project and the game never opens them. Keys as in Key()
		std::set<std::string> UnusedModels(const fs::path& assetDir, const fs::path& projectFile, uint64_t& bytes) {
			std::set<std::string> unused;
			bytes = 0;
			std::error_code ec;
			std::vector<fs::path> models;
			std::string texts;
			auto scan = [&](const fs::path& file) {
				std::string text;
				if (!AssetPack::IsTextFile(file, text) || !ReadText(file, text)) return;   // images and sounds: not read
				texts += Lower(text);
				texts += '\n';
			};
			scan(projectFile);
			for (fs::recursive_directory_iterator it(assetDir, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
				if (it->is_directory(ec)) {
					if (SkipAsset(fs::relative(it->path(), assetDir, ec), true)) it.disable_recursion_pending();   // build objects
					continue;
				}
				if (!it->is_regular_file(ec)) continue;
				if (IsModelFile(it->path())) models.push_back(it->path());
				else scan(it->path());
			}
			for (const fs::path& model : models) {
				if (texts.find(Lower(model.filename().string())) != std::string::npos) continue;
				unused.insert(Key(model));
				bytes += fs::file_size(model, ec);
			}
			return unused;
		}

		// Folders of the build profile left out of the game (keys as in Key())
		bool IsExcluded(const fs::path& path, const std::vector<fs::path>& excluded) {
			for (const fs::path& folder : excluded)
				if (Key(path) == Key(folder) || IsUnder(path, folder)) return true;
			return false;
		}

		void AddFolder(Collection& files, size_t mount, const fs::path& folder, const fs::path& relativeTo, bool filter,
			const std::set<std::string>* leaveOut = nullptr, const std::vector<fs::path>* excluded = nullptr) {
			std::error_code ec;
			if (!fs::is_directory(folder, ec)) return;
			for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
				const fs::path relative = fs::relative(it->path(), relativeTo, ec);
				const bool directory = it->is_directory(ec);
				if ((filter && SkipAsset(relative, directory)) || (directory && excluded && IsExcluded(it->path(), *excluded))) {
					if (directory) it.disable_recursion_pending();
					continue;
				}
				if (directory || !it->is_regular_file(ec)) continue;
				if (leaveOut && leaveOut->count(Key(it->path()))) continue;
				files.Add(mount, it->path());
			}
		}

		// What the engine made from the files that go in (Cache/): the game does not make it again on its first start
		void AddCache(Collection& files, size_t mount, const fs::path& projectDir, bool keepImages) {
			static const std::set<std::string> images = { ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".psd" };
			const fs::path cache = projectDir / "Cache";
			const size_t count = files.Files.size();
			size_t textures = 0, missing = 0, models = 0;
			uintmax_t left = 0;
			for (size_t i = 0; i < count; ++i) {
				if (files.FileMounts[i] != mount || !images.count(Lower(files.Files[i].extension().string()))) continue;
				bool found = false;
				for (const bool color : { false, true }) {
					const fs::path entry = TextureDiskCache::Find(cache / "Textures", files.Files[i], color);
					if (!entry.empty()) { files.Add(mount, entry); textures++; found = true; }
				}
				if (!found) missing++;
				else if (!keepImages) {
					std::error_code size;
					const uintmax_t bytes = fs::file_size(files.Files[i], size);
					if (const std::string standIn = TextureDiskCache::StandInFor(files.Files[i]); !standIn.empty()) { files.Instead[i] = standIn; if (!size) left += bytes; }
				}
			}
			for (const ModelCache::Entry& entry : ModelCache::Current(cache / "Models", projectDir))
				if (files.Known.count(Key(entry.Source))) { files.Add(mount, entry.File); models++; }
			std::error_code ec;
			for (fs::directory_iterator it(cache / "Geometry", ec), end; !ec && it != end; it.increment(ec))
				if (Lower(it->path().extension().string()) == ".lcl") files.Add(mount, it->path());
			LNX_LOG_INFO("Compile Project: {0} textures and {1} models go already prepared; {2} images were never loaded here; {3} MB of images stay out", textures, models, missing, left >> 20);
		}

		bool CopyInto(const fs::path& from, const fs::path& to, std::string& error) {
			std::error_code ec;
			fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
			if (ec) { error = "Could not copy " + from.string() + " to " + to.string() + ": " + ec.message(); return false; }
			return true;
		}

		uint64_t NewBuildId() {
			std::random_device device;
			const uint64_t time = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
			return (static_cast<uint64_t>(device()) << 32 ^ device()) ^ time;
		}
	}

	fs::path FindRuntimeDirectory() {
		const fs::path exe = ExecutableDir();
		std::error_code ec;
		const std::string folder = std::string(Configuration()) + "-windows-x86_64";
		const fs::path candidates[] = {
			exe,                                                    // built into the same folder
			exe.parent_path() / "Lunex-Runtime",                    // bin/<config>/Lunex-Editor -> bin/<config>/Lunex-Runtime
			fs::current_path(ec).parent_path() / "bin" / folder / "Lunex-Runtime",   // working folder: Lunex-Editor
		};
		for (const fs::path& dir : candidates)
			if (fs::exists(dir / "Lunex-Runtime.exe", ec)) return dir;
		return {};
	}

	fs::path FindEngineDirectory() {
		std::error_code ec;
		// The working folder, then the program's folder and the ones above it: the editor started from
		// bin/<config>/Lunex-Editor finds the Lunex-Editor folder of the repository
		std::vector<fs::path> candidates = { fs::current_path(ec), fs::current_path(ec) / "Lunex-Editor" };
		for (fs::path dir = ExecutableDir(); !dir.empty(); dir = dir.parent_path()) {
			candidates.push_back(dir);
			candidates.push_back(dir / "Lunex-Editor");
			if (dir == dir.parent_path()) break;
		}
		// A whole one first (its shaders and the editor's icons): an old copy of assets next to the program has
		// no Resources and would load shaders out of date
		for (const bool whole : { true, false })
			for (const fs::path& dir : candidates)
				if (fs::exists(dir / "assets" / "shaders", ec) && (!whole || fs::exists(dir / "Resources", ec)))
					return fs::absolute(dir, ec).lexically_normal();
		return {};
	}

	std::string SafeFileName(const std::string& name) {
		std::string safe;
		for (char c : name) {
			const unsigned char u = static_cast<unsigned char>(c);
			safe += (std::isalnum(u) || c == ' ' || c == '-' || c == '_' || c == '.' || u >= 0x80) ? c : '_';
		}
		while (!safe.empty() && (safe.back() == ' ' || safe.back() == '.')) safe.pop_back();
		while (!safe.empty() && safe.front() == ' ') safe.erase(safe.begin());
		return safe;
	}

	GameExportResult Export(const GameExportSettings& settings, const AssetPack::Progress& progress) {
		const auto started = std::chrono::steady_clock::now();
		GameExportResult result;
		auto report = [&](float fraction, const std::string& message) {
			if (progress) progress(fraction, message);
		};
		auto fail = [&](const std::string& error) {
			result.Error = error;
			LNX_LOG_ERROR("Compile Project: {0}", error);
			return result;
		};
		std::error_code ec;

		// ---- The project
		const fs::path projectFile = fs::absolute(settings.ProjectFile, ec).lexically_normal();
		if (!fs::is_regular_file(projectFile, ec)) return fail("Project file not found: " + projectFile.string());
		const fs::path projectDir = projectFile.parent_path();

		std::string projectName, startScene, renderEngine;
		fs::path assetDir;
		try {
			const YAML::Node root = YAML::LoadFile(projectFile.string());
			const YAML::Node project = root["Project"];
			if (!project) return fail(projectFile.string() + " is not a Lunex project");
			projectName = project["Name"] ? project["Name"].as<std::string>() : projectFile.parent_path().filename().string();
			startScene = project["StartScene"] ? project["StartScene"].as<std::string>() : "";
			assetDir = projectDir / (project["AssetDirectory"] ? project["AssetDirectory"].as<std::string>() : "Assets");
			if (project["Settings"] && project["Settings"]["RenderEngine"]) renderEngine = project["Settings"]["RenderEngine"].as<std::string>();
		}
		catch (const std::exception& e) {
			return fail("Could not read " + projectFile.string() + ": " + e.what());
		}
		const BuildProfile& profile = settings.Profile;
		if (!settings.StartScene.empty()) startScene = settings.StartScene;
		else if (!profile.StartScene.empty()) startScene = profile.StartScene;
		if (!settings.RenderEngine.empty()) renderEngine = settings.RenderEngine;
		else if (!profile.RenderEngine.empty()) renderEngine = profile.RenderEngine;
		if (startScene.empty()) return fail("The project has no start scene (Project Settings > Start Scene)");
		const fs::path startScenePath = fs::path(startScene).is_absolute() ? fs::path(startScene) : assetDir / startScene;
		if (!fs::exists(startScenePath, ec)) return fail("Start scene not found: " + startScenePath.string());

		std::vector<fs::path> excluded;
		for (const std::string& folder : profile.ExcludeFolders) {
			if (folder.empty()) continue;
			const fs::path path = (assetDir / fs::u8path(folder)).lexically_normal();
			if (Key(path) == Key(assetDir) || !IsUnder(path, assetDir)) return fail("Excluded folder outside the assets: " + folder);
			excluded.push_back(path);
		}
		if (IsExcluded(startScenePath, excluded)) return fail("The start scene is in a folder the profile leaves out: " + startScene);

		std::string gameName = SafeFileName(!settings.GameName.empty() ? settings.GameName : !profile.GameName.empty() ? profile.GameName : projectName);
		if (gameName.empty()) gameName = "Game";

		const fs::path engineDir = settings.EngineDirectory.empty() ? FindEngineDirectory() : fs::absolute(settings.EngineDirectory, ec);
		if (engineDir.empty() || !fs::exists(engineDir / "assets" / "shaders", ec))
			return fail("Engine assets (assets/shaders) not found; run from the Lunex-Editor folder");
		const fs::path runtimeDir = settings.RuntimeDirectory.empty() ? FindRuntimeDirectory() : fs::absolute(settings.RuntimeDirectory, ec);
		if (runtimeDir.empty() || !fs::exists(runtimeDir / "Lunex-Runtime.exe", ec))
			return fail(std::string("Lunex-Runtime.exe not found: build the Lunex-Runtime project (") + Configuration() + ")");
		if (settings.OutputDirectory.empty()) return fail("No output folder");
		const fs::path outputDir = fs::absolute(settings.OutputDirectory, ec).lexically_normal();
		if (IsUnder(outputDir, projectDir) || Key(outputDir) == Key(projectDir))
			return fail("The game folder can't be inside the project (it would pack itself)");

		LNX_LOG_INFO("Compile Project: {0} -> {1} (profile {2}, {3}, {4})", projectName, outputDir.string(), profile.Name,
			BuildConfigurationName(profile.Configuration), profile.GraphicsApi);

		// ---- Scripts: compiled now, the game only loads the DLLs
		report(0.02f, "Compiling scripts");
		std::set<std::string> scripts;
		std::vector<fs::path> scriptFiles;
		for (fs::recursive_directory_iterator it(assetDir, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
			if (it->is_directory(ec) && IsExcluded(it->path(), excluded)) { it.disable_recursion_pending(); continue; }
			const std::string ext = Lower(it->path().extension().string());
			if (ext != ".lunex" && ext != ".luprefab") continue;
			std::string text;
			if (!ReadText(it->path(), text)) continue;
			for (const std::string& path : ScriptPathsIn(text)) {
				fs::path file = fs::path(path).is_absolute() ? fs::path(path) : assetDir / path;
				file = file.lexically_normal();
				if (scripts.insert(Key(file)).second) scriptFiles.push_back(file);
			}
		}
		for (size_t i = 0; i < scriptFiles.size(); ++i) {
			const fs::path& script = scriptFiles[i];
			report(0.02f + 0.18f * static_cast<float>(i) / static_cast<float>(scriptFiles.size()), "Compiling " + script.filename().string());
			if (!settings.CompileScripts) {
				if (!fs::exists(ScriptBuild::GetDllPath(script), ec)) return fail("Script not compiled: " + script.string());
				continue;
			}
			std::string dll;
			if (!ScriptBuild::Compile(script, dll)) {
				std::string message = "Script failed to compile: " + script.filename().string();
				const ScriptBuildStatus status = ScriptBuild::GetStatus(script);
				for (size_t e = 0; e < status.Errors.size() && e < 8; ++e) message += "\n  " + status.Errors[e];
				return fail(message);
			}
			if (!IsUnder(script, projectDir)) result.Warnings.push_back("Script outside the project, packed from its folder: " + script.string());
		}
		result.Scripts = scriptFiles.size();

		// ---- Plugins: the enabled ones compiled; disabled and editor-only ones stay out
		{
			report(0.19f, "Compiling plugins");
			std::vector<fs::path> pluginDlls, pluginsLeftOut;
			std::string pluginError;
			if (settings.CompileScripts && !Plugins::CompileForGame(assetDir, pluginDlls, pluginsLeftOut, pluginError)) return fail(pluginError);
			for (const fs::path& folder : pluginsLeftOut) excluded.push_back(folder.lexically_normal());
			if (!pluginDlls.empty()) LNX_LOG_INFO("Compile Project: {0} plugins", pluginDlls.size());
		}

		// ---- Files
		report(0.2f, "Collecting assets");
		Collection files;
		const size_t projectMount = files.AddMount("Project", projectDir);
		const size_t engineMount = files.AddMount("Engine", engineDir);

		files.Add(projectMount, projectFile);
		for (const auto& entry : fs::directory_iterator(projectDir, fs::directory_options::skip_permission_denied, ec)) {
			const std::string ext = Lower(entry.path().extension().string());
			// AudioMixer.yaml; not the build profiles (paths of this machine, the game gets its own profile)
			if (entry.is_regular_file(ec) && (ext == ".yaml" || ext == ".yml") && Key(entry.path()) != Key(BuildProfiles::FileFor(projectFile)))
				files.Add(projectMount, entry.path());
		}
		uint64_t unusedBytes = 0;
		const std::set<std::string> unusedModels = UnusedModels(assetDir, projectFile, unusedBytes);
		if (!unusedModels.empty())
			result.Warnings.push_back("Left out " + std::to_string(unusedModels.size()) + " model files no asset uses (" +
				std::to_string(unusedBytes >> 20) + " MB)");
		AddFolder(files, projectMount, assetDir, assetDir, true, &unusedModels, &excluded);
		// Script DLLs outside the asset folder
		size_t externals = 0;
		for (const fs::path& script : scriptFiles) {
			const fs::path dll = ScriptBuild::GetDllPath(script);
			if (!fs::exists(dll, ec)) continue;
			if (const auto mount = files.MountOf(dll)) files.Add(*mount, dll);
			else files.Add(files.AddMount("External/" + std::to_string(externals++), script.parent_path()), dll);   // its path in the scenes is the script's
		}

		// What the engine reads from its working folder
		for (const char* folder : { "assets/shaders", "assets/Fonts", "assets/InputConfigs", "assets/cache/shader", "assets/cache/spirv", "assets/Materials" })
			AddFolder(files, engineMount, engineDir / folder, engineDir, false);
		for (const char* file : { "Resources/Icons/LunexLogo/LunexLogo.png", "Resources/Icons/HierarchyPanel/CameraIcon.png",
			"Resources/Icons/EntityIcons/LightIcon.png", "Resources/Icons/ContentBrowser/AudioIcon.png" })
			if (fs::exists(engineDir / file, ec)) files.Add(engineMount, engineDir / file);

		// Files the project points to: inside it, in the engine or anywhere on the disk
		while (!files.ToScan.empty()) {
			const size_t index = files.ToScan.front();
			files.ToScan.pop_front();
			if (files.FileMounts[index] == engineMount) continue;   // the engine's own files point nowhere else
			std::string text;
			if (!ReadText(files.Files[index], text)) continue;

			for (const std::string& written : AssetPack::FindAbsolutePaths(text)) {
				const fs::path path = fs::path(written).lexically_normal();
				if (!fs::is_regular_file(path, ec)) continue;
				if (const auto mount = files.MountOf(path)) {
					// Inside the project but not in its asset folder, or an engine file: only that file
					files.Add(*mount, path);
					continue;
				}
				const fs::path folder = path.parent_path();
				const size_t mount = files.AddMount("External/" + std::to_string(externals++), folder);
				if (FolderSize(folder, kMaxExternalFolder) <= kMaxExternalFolder) AddFolder(files, mount, folder, folder, true);
				else {
					files.Add(mount, path);
					result.Warnings.push_back("Folder too big to pack whole, only the file was packed: " + path.string());
				}
			}
			for (const std::string& relative : EngineRelativePaths(text)) {
				const fs::path path = (engineDir / relative).lexically_normal();
				if (fs::is_regular_file(path, ec)) files.Add(engineMount, path);
				// (a scan of the Nature tool is its folder)
				else if (fs::is_regular_file(path / "scan.yaml", ec)) for (const auto& entry : fs::directory_iterator(path, ec)) if (entry.is_regular_file(ec)) files.Add(engineMount, entry.path());
			}
		}

		if (std::any_of(files.Files.begin(), files.Files.end(), [](const fs::path& file) { const std::string ext = Lower(file.extension().string()); return ext == Nature::kAssetExtension || ext == kHairExtension; }))
			AddFolder(files, engineMount, engineDir / Nature::kMossScan, engineDir, false);

		if (profile.IncludeCache) AddCache(files, projectMount, projectDir, profile.KeepImages);   // (after the scan: they point nowhere)

		// ---- Manifest
		YAML::Emitter manifest;
		manifest << YAML::BeginMap;
		manifest << YAML::Key << "Game" << YAML::Value << gameName;
		manifest << YAML::Key << "Project" << YAML::Value << ("Project/" + fs::relative(projectFile, projectDir).generic_string());
		manifest << YAML::Key << "StartScene" << YAML::Value << startScene;
		manifest << YAML::Key << "RenderEngine" << YAML::Value << renderEngine;
		manifest << YAML::Key << "Engine" << YAML::Value << "Engine";
		manifest << YAML::Key << "Configuration" << YAML::Value << Configuration();   // of the engine that built it
		manifest << YAML::Key << "BuildConfiguration" << YAML::Value << BuildConfigurationName(profile.Configuration);
		BuildProfile packed = profile;
		packed.OutputDirectory.clear();   // a folder of this machine
		packed.GameName = gameName;
		packed.StartScene = startScene;
		packed.RenderEngine = renderEngine;
		manifest << YAML::Key << "Profile" << YAML::Value;
		packed.Save(manifest);
		manifest << YAML::EndMap;

		AssetPack::Writer writer;
		for (const auto& mount : files.Mounts) writer.AddMount(mount.Name, mount.Source);
		for (size_t i = 0; i < files.Files.size(); ++i) {
			const auto instead = files.Instead.find(i);
			writer.AddFile(files.FileMounts[i], files.Files[i], instead != files.Instead.end() ? instead->second : std::string());
		}
		writer.AddText(AssetPack::kManifestEntry, manifest.c_str());

		// ---- The game folder
		fs::create_directories(outputDir, ec);
		if (!fs::is_directory(outputDir, ec)) return fail("Could not create " + outputDir.string());
		const fs::path pack = outputDir / (gameName + AssetPack::kExtension);
		std::string error;
		report(0.25f, "Packing " + std::to_string(writer.FileCount()) + " files");
		const bool written = writer.Write(pack, NewBuildId(), error, [&](float fraction, const std::string& file) {
			report(0.25f + 0.7f * fraction, "Packing " + file);
		});
		if (!written) return fail(error);

		report(0.96f, "Copying the runtime");
		const fs::path exe = outputDir / (gameName + ".exe");
		if (!CopyInto(runtimeDir / "Lunex-Runtime.exe", exe, error)) return fail(error);
		std::set<std::string> copied;
		for (const auto& entry : fs::directory_iterator(runtimeDir, ec)) {
			if (!entry.is_regular_file(ec) || Lower(entry.path().extension().string()) != ".dll") continue;
			if (!CopyInto(entry.path(), outputDir / entry.path().filename(), error)) return fail(error);
			copied.insert(Lower(entry.path().filename().string()));
		}
#ifdef _WIN32
		// The Visual C++ runtime next to the game: it starts on a machine without the redistributable
		wchar_t system[MAX_PATH];
		if (GetSystemDirectoryW(system, MAX_PATH) > 0) {
			for (const char* dll : { "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "vcruntime140.dll", "vcruntime140_1.dll", "concrt140.dll" }) {
				const fs::path source = fs::path(system) / dll;
				if (!copied.count(dll) && fs::exists(source, ec)) CopyInto(source, outputDir / dll, error);
			}
		}
#endif

		result.Success = true;
		result.Executable = exe;
		result.Files = writer.FileCount();
		result.PackBytes = fs::file_size(pack, ec);
		result.Seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count();
		for (const std::string& warning : result.Warnings) LNX_LOG_WARN("Compile Project: {0}", warning);
		LNX_LOG_INFO("Compile Project: {0} ready, {1} files, {2:.1f} MB, {3} scripts, {4:.1f} s", exe.string(), result.Files,
			static_cast<double>(result.PackBytes) / (1024.0 * 1024.0), result.Scripts, result.Seconds);
		report(1.0f, "Done");
		return result;
	}

}
