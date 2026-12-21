#include "stpch.h"
#include "PluginManager.h"

#include "Log/Log.h"
#include "Scripting/Blueprint/Blueprint.h"
#include "Scripting/Bindings/ScriptBindings.h"
#include "Scripting/ScriptBuild.h"
#include "../../../Lunex-ScriptCore/src/LunexPlugin.h"

#include <yaml-cpp/yaml.h>

#include <fstream>
#include <memory>
#include <unordered_map>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#else
#include <dlfcn.h>
#endif

namespace Lunex::Plugins {

	namespace fs = std::filesystem;

	namespace {

		struct CommandEntry {
			std::string Plugin, Name, Help;
			PluginCommandFn Run = nullptr;
			void* User = nullptr;
		};

		// A plugin in memory. Kept behind a pointer: its PluginHost is given to the plugin
		struct Loaded {
			std::string Name;
			void* Module = nullptr;
			Lunex::Plugin* Instance = nullptr;
			void (*Destroy)(Lunex::Plugin*) = nullptr;
			PluginHost Host;
			std::string DllPath;     // what was compiled
			std::string LoadedCopy;  // what was loaded (the compiled one stays replaceable)
		};

		struct State {
			fs::path AssetDirectory;
			std::vector<PluginInfo> Plugins;
			std::vector<std::unique_ptr<Loaded>> Loaded;
			std::vector<CommandEntry> Commands;
			std::vector<MenuItem> Menus;
			bool Editor = false;
			bool ScenePlaying = false;
		};
		State& S() { static State state; return state; }

		PluginInfo* Info(const std::string& name) {
			for (PluginInfo& p : S().Plugins) if (p.Name == name) return &p;
			return nullptr;
		}

		Loaded* LoadedOf(const std::string& name) {
			for (auto& l : S().Loaded) if (l->Name == name) return l.get();
			return nullptr;
		}

		const std::string& NameOf(void* plugin) { return static_cast<Loaded*>(plugin)->Name; }

		// ---- What plugins call (PluginHost)
		void HostLog(void* plugin, int level, const char* text) {
			const std::string& name = NameOf(plugin);
			if (level >= 2) LNX_LOG_ERROR("[{0}] {1}", name, text ? text : "");
			else if (level == 1) LNX_LOG_WARN("[{0}] {1}", name, text ? text : "");
			else LNX_LOG_INFO("[{0}] {1}", name, text ? text : "");
		}

		void HostRegisterService(void* plugin, const char* name, const void* table) {
			if (!name || !*name) return;
			ScriptBindings::RegisterService(name, table);
			if (PluginInfo* info = Info(NameOf(plugin))) info->Services.push_back(name);
		}

		const void* HostFindService(const char* name) { return ScriptBindings::FindService(name); }

		void HostAddCommand(void* plugin, const char* name, const char* help, PluginCommandFn run, void* user) {
			if (!name || !*name || !run) return;
			const std::string& owner = NameOf(plugin);
			for (const CommandEntry& c : S().Commands)
				if (c.Name == name) { LNX_LOG_ERROR("[{0}] the console command {1} belongs to {2}", owner, name, c.Plugin); return; }
			S().Commands.push_back({ owner, name, help ? help : "", run, user });
			if (PluginInfo* info = Info(owner)) info->Commands.push_back(name);
		}

		void HostAddNode(void* plugin, const PluginNodeDesc* node) {
			if (!node) return;
			const std::string& owner = NameOf(plugin);
			if (Blueprint::AddPluginNode(owner, *node))
				if (PluginInfo* info = Info(owner)) info->Nodes.push_back(node->Type);
		}

		void HostAddMenuItem(void* plugin, const char* path, PluginMenuFn run, void* user) {
			if (!path || !*path || !run) return;
			const std::string& owner = NameOf(plugin);
			S().Menus.push_back({ owner, path, [run, user] { run(user); } });
			if (PluginInfo* info = Info(owner)) info->MenuItems.push_back(path);
		}

		bool HostIsEditor() { return S().Editor; }

		int HostGetFolder(void* plugin, char* out, int size) {
			const PluginInfo* info = Info(NameOf(plugin));
			return ScriptBindings::CopyText(info ? info->Folder.generic_string() : std::string(), out, size);
		}

		// ---- Modules
		void* OpenModule(const std::string& path, std::string& error) {
#ifdef _WIN32
			HMODULE module = LoadLibraryW(fs::path(path).wstring().c_str());
			if (!module) error = "could not load " + path + " (error " + std::to_string(GetLastError()) + ")";
			return module;
#else
			void* module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
			if (!module) { const char* why = dlerror(); error = why ? why : "could not load " + path; }
			return module;
#endif
		}

		void* Symbol(void* module, const char* name) {
#ifdef _WIN32
			return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
#else
			return dlsym(module, name);
#endif
		}

		void CloseModule(void* module) {
			if (!module) return;
#ifdef _WIN32
			FreeLibrary(static_cast<HMODULE>(module));
#else
			dlclose(module);
#endif
		}

		// ---- Descriptors
		bool ReadDescriptor(const fs::path& file, PluginInfo& out) {
			try {
				YAML::Node root = YAML::LoadFile(file.string());
				YAML::Node p = root["Plugin"];
				if (!p) return false;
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
				LNX_LOG_ERROR("Plugins: could not read {0}: {1}", file.string(), e.what());
				return false;
			}
		}

		bool WriteEnabled(const PluginInfo& info, bool enabled) {
			try {
				YAML::Node root = YAML::LoadFile(info.Descriptor.string());
				root["Plugin"]["Enabled"] = enabled;
				YAML::Emitter out;
				out << root;
				std::ofstream file(info.Descriptor);
				file << out.c_str() << "\n";
				return file.good();
			}
			catch (const std::exception&) { return false; }
		}

		std::vector<PluginInfo> Discover(const fs::path& assetDirectory) {
			std::vector<PluginInfo> found;
			std::error_code ec;
			const fs::path root = assetDirectory / "Plugins";
			if (!fs::is_directory(root, ec)) return found;
			for (const auto& folder : fs::directory_iterator(root, ec)) {
				if (!folder.is_directory(ec)) continue;
				for (const auto& file : fs::directory_iterator(folder.path(), ec)) {
					if (file.path().extension() != ".luplugin") continue;
					PluginInfo info;
					if (ReadDescriptor(file.path(), info)) found.push_back(info);
					break;
				}
			}
			std::sort(found.begin(), found.end(), [](const PluginInfo& a, const PluginInfo& b) { return a.Name < b.Name; });
			return found;
		}

		bool Compile(PluginInfo& info, std::string& dll) {
			std::vector<fs::path> sources = SourcesOf(info);
			if (sources.empty() && !ScriptBuild::IsPrebuiltOnly()) { info.Errors.push_back("No module " + info.Module.filename().string()); return false; }
			const std::vector<fs::path> extra(sources.size() > 1 ? sources.begin() + 1 : sources.end(), sources.end());
			if (ScriptBuild::Compile(info.Module, dll, extra)) return true;
			const ScriptBuildStatus status = ScriptBuild::GetStatus(info.Module);
			info.Errors = status.Errors.empty() ? std::vector<std::string>{ "Compile failed" } : status.Errors;
			return false;
		}

		bool Load(PluginInfo& info) {
			info.Errors.clear();
			info.Services.clear(); info.Commands.clear(); info.Nodes.clear(); info.MenuItems.clear();
			std::string dll;
			if (!Compile(info, dll)) {
				for (const std::string& e : info.Errors) LNX_LOG_ERROR("Plugin {0}: {1}", info.Name, e);
				return false;
			}
			auto loaded = std::make_unique<Loaded>();
			loaded->Name = info.Name;
			loaded->DllPath = dll;
			loaded->LoadedCopy = ScriptBuild::MakeLoadableCopy(dll);
			std::string error;
			loaded->Module = OpenModule(loaded->LoadedCopy, error);
			if (!loaded->Module) { info.Errors.push_back(error); LNX_LOG_ERROR("Plugin {0}: {1}", info.Name, error); return false; }
			using VersionFn = uint32_t (*)();
			using CreateFn = Lunex::Plugin* (*)();
			auto version = reinterpret_cast<VersionFn>(Symbol(loaded->Module, "Lunex_GetPluginAPIVersion"));
			auto create = reinterpret_cast<CreateFn>(Symbol(loaded->Module, "Lunex_CreatePlugin"));
			loaded->Destroy = reinterpret_cast<void (*)(Lunex::Plugin*)>(Symbol(loaded->Module, "Lunex_DestroyPlugin"));
			if (!version || !create || !loaded->Destroy) error = "the module has no LUNEX_PLUGIN(...)";
			else if (version() != PLUGIN_API_VERSION) error = "built for plugin API " + std::to_string(version()) + ", the engine has " + std::to_string(PLUGIN_API_VERSION);
			if (!error.empty()) {
				CloseModule(loaded->Module);
				info.Errors.push_back(error);
				LNX_LOG_ERROR("Plugin {0}: {1}", info.Name, error);
				return false;
			}
			loaded->Host.Plugin = loaded.get();
			loaded->Host.Log = HostLog;
			loaded->Host.RegisterService = HostRegisterService;
			loaded->Host.FindService = HostFindService;
			loaded->Host.AddCommand = HostAddCommand;
			loaded->Host.AddNode = HostAddNode;
			loaded->Host.AddMenuItem = HostAddMenuItem;
			loaded->Host.IsEditor = HostIsEditor;
			loaded->Host.GetFolder = HostGetFolder;
			loaded->Instance = create();
			Loaded* l = loaded.get();
			S().Loaded.push_back(std::move(loaded));
			l->Instance->SetHost(&l->Host);
			l->Instance->OnLoad();
			if (S().ScenePlaying) l->Instance->OnSceneStart();
			info.Loaded = true;
			LNX_LOG_INFO("Plugin {0} {1} loaded ({2} services, {3} commands, {4} nodes, {5} menu items)", info.Name, info.Version,
				info.Services.size(), info.Commands.size(), info.Nodes.size(), info.MenuItems.size());
			return true;
		}

		void Unload(std::string name) {   // a copy: callers pass the name of the plugin being erased
			auto& all = S().Loaded;
			auto it = std::find_if(all.begin(), all.end(), [&](const auto& l) { return l->Name == name; });
			if (it == all.end()) return;
			Loaded& l = **it;
			if (S().ScenePlaying) l.Instance->OnSceneStop();
			l.Instance->OnUnload();
			// What it added points into its module: gone before the module is
			auto& commands = S().Commands;
			commands.erase(std::remove_if(commands.begin(), commands.end(), [&](const CommandEntry& c) { return c.Plugin == name; }), commands.end());
			auto& menus = S().Menus;
			menus.erase(std::remove_if(menus.begin(), menus.end(), [&](const MenuItem& m) { return m.Plugin == name; }), menus.end());
			Blueprint::RemovePluginNodes(name);
			if (PluginInfo* info = Info(name)) {
				for (const std::string& service : info->Services) ScriptBindings::UnregisterService(service.c_str());
				info->Loaded = false;
			}
			l.Destroy(l.Instance);
			CloseModule(l.Module);
			ScriptBuild::CleanupLoadableCopies(l.DllPath);
			all.erase(it);
			LNX_LOG_INFO("Plugin {0} unloaded", name);
		}

		bool Wanted(const PluginInfo& info) { return info.Enabled && (S().Editor || !info.EditorOnly); }

		template<typename Fn>
		void ForEachLoaded(Fn&& fn) { for (auto& l : S().Loaded) if (l->Instance) fn(*l->Instance); }
	}

	std::vector<fs::path> SourcesOf(const PluginInfo& plugin) {
		std::vector<fs::path> sources;
		std::error_code ec;
		if (fs::exists(plugin.Module, ec)) sources.push_back(plugin.Module);
		for (fs::recursive_directory_iterator it(plugin.Folder, ec), end; it != end && !ec; it.increment(ec)) {
			const std::string folder = it->path().filename().string();
			if (it->is_directory(ec) && (folder == "bin" || folder == "bin-int")) { it.disable_recursion_pending(); continue; }
			if (!it->is_regular_file(ec) || it->path().extension() != ".cpp") continue;
			if (fs::equivalent(it->path(), plugin.Module, ec)) continue;
			sources.push_back(it->path());
		}
		return sources;
	}

	void LoadProject(const fs::path& assetDirectory) {
		UnloadAll();
		S().AssetDirectory = assetDirectory;
		S().Plugins = Discover(assetDirectory);
		for (PluginInfo& info : S().Plugins)
			if (Wanted(info)) Load(info);
	}

	void UnloadAll() {
		while (!S().Loaded.empty()) Unload(S().Loaded.back()->Name);
		S().Plugins.clear();
	}

	bool Reload(const std::string& name) {
		PluginInfo* info = Info(name);
		if (!info) return false;
		Unload(name);
		PluginInfo fresh;
		if (ReadDescriptor(info->Descriptor, fresh)) *info = fresh;
		return Wanted(*info) && Load(*info);
	}

	bool SetEnabled(const std::string& name, bool enabled) {
		PluginInfo* info = Info(name);
		if (!info || !WriteEnabled(*info, enabled)) return false;
		info->Enabled = enabled;
		if (!enabled) { Unload(name); return true; }
		return Wanted(*info) && (info->Loaded || Load(*info));
	}

	bool Create(const std::string& name, std::string& error) {
		if (S().AssetDirectory.empty()) { error = "No project open"; return false; }
		std::string clean;
		for (char c : name) if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') clean += c;
		if (clean.empty() || std::isdigit(static_cast<unsigned char>(clean[0]))) { error = "Use letters, digits and _ (not starting with a digit)"; return false; }
		std::string lower = clean;
		std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const fs::path folder = S().AssetDirectory / "Plugins" / clean;
		std::error_code ec;
		if (fs::exists(folder, ec)) { error = "Plugins/" + clean + " already exists"; return false; }
		fs::create_directories(folder, ec);
		if (ec) { error = ec.message(); return false; }
		{
			std::ofstream d(folder / (clean + ".luplugin"));
			d << "Plugin:\n  Name: " << clean << "\n  Version: 1.0\n  Description: \"\"\n  Author: \"\"\n  Enabled: true\n  EditorOnly: false\n  Module: " << clean << ".cpp\n";
		}
		{
			std::ofstream s(folder / (clean + ".cpp"));
			s << "#include \"LunexPlugin.h\"\n\n"
				"// " << clean << ": a plugin of this project (Lunex-ScriptCore/src/LunexPlugin.h)\n\n"
				"class " << clean << " : public Lunex::Plugin {\n"
				"public:\n"
				"    void OnLoad() override {\n"
				"        Log(\"" << clean << " loaded\");\n"
				"        AddCommand(\"" << lower << "\", \"what " << clean << " does\", [](const std::string& args) { return \"" << clean << ": \" + args; });\n"
				"        Node(\"" << clean << ".Double\", \"Double\", \"" << clean << "\").In(\"Value\").Out(\"Result\").Pure()\n"
				"            .Run([](Lunex::PluginNode& n) { n.SetFloat(0, n.Float(0) * 2.0f); });\n"
				"        AddMenuItem(\"" << clean << "/Say Hello\", [this] { Log(\"Hello from " << clean << "\"); });\n"
				"    }\n\n"
				"    void OnUpdate(float deltaTime) override {}\n"
				"};\n\n"
				"LUNEX_PLUGIN(" << clean << ")\n";
		}
		PluginInfo info;
		if (!ReadDescriptor(folder / (clean + ".luplugin"), info)) { error = "Could not read the new descriptor"; return false; }
		S().Plugins.push_back(info);
		std::sort(S().Plugins.begin(), S().Plugins.end(), [](const PluginInfo& a, const PluginInfo& b) { return a.Name < b.Name; });
		PluginInfo* created = Info(clean);
		if (!Load(*created)) { error = created->Errors.empty() ? "Could not load it" : created->Errors.front(); return false; }
		return true;
	}

	const std::vector<PluginInfo>& GetPlugins() { return S().Plugins; }
	const std::vector<MenuItem>& GetMenuItems() { return S().Menus; }

	std::vector<Command> GetCommands() {
		std::vector<Command> out;
		for (const CommandEntry& c : S().Commands) out.push_back({ c.Plugin, c.Name, c.Help });
		return out;
	}

	bool RunCommand(const std::string& line, std::string& output) {
		const size_t start = line.find_first_not_of(" \t");
		if (start == std::string::npos) return false;
		const size_t space = line.find_first_of(" \t", start);
		const std::string name = line.substr(start, space == std::string::npos ? std::string::npos : space - start);
		std::string args = space == std::string::npos ? std::string() : line.substr(line.find_first_not_of(" \t", space) == std::string::npos ? line.size() : line.find_first_not_of(" \t", space));
		for (const CommandEntry& c : S().Commands) {
			if (c.Name != name) continue;
			char buffer[1024];
			const int n = c.Run(c.User, args.c_str(), buffer, sizeof(buffer));
			if (n < static_cast<int>(sizeof(buffer))) output.assign(buffer, n > 0 ? static_cast<size_t>(n) : 0);
			else {
				std::string big(static_cast<size_t>(n) + 1, '\0');
				c.Run(c.User, args.c_str(), big.data(), n + 1);
				big.resize(static_cast<size_t>(n));
				output = big;
			}
			return true;
		}
		return false;
	}

	void SetEditor(bool editor) { S().Editor = editor; }
	bool IsEditor() { return S().Editor; }

	void SceneStart() {
		if (S().ScenePlaying) return;
		S().ScenePlaying = true;
		ForEachLoaded([](Lunex::Plugin& p) { p.OnSceneStart(); });
	}

	void SceneUpdate(float deltaTime) { if (S().ScenePlaying) ForEachLoaded([deltaTime](Lunex::Plugin& p) { p.OnUpdate(deltaTime); }); }

	void SceneStop() {
		if (!S().ScenePlaying) return;
		S().ScenePlaying = false;
		ForEachLoaded([](Lunex::Plugin& p) { p.OnSceneStop(); });
	}

	void EditorUpdate(float deltaTime) { ForEachLoaded([deltaTime](Lunex::Plugin& p) { p.OnEditorUpdate(deltaTime); }); }

	bool CompileForGame(const fs::path& assetDirectory, std::vector<fs::path>& dlls, std::vector<fs::path>& leftOut, std::string& error) {
		for (PluginInfo info : Discover(assetDirectory)) {
			if (!info.Enabled || info.EditorOnly) { leftOut.push_back(info.Folder); continue; }
			std::string dll;
			if (!Compile(info, dll)) {
				error = "Plugin " + info.Name + " failed to compile";
				for (size_t i = 0; i < info.Errors.size() && i < 8; ++i) error += "\n  " + info.Errors[i];
				return false;
			}
			dlls.push_back(dll);
		}
		return true;
	}

}
