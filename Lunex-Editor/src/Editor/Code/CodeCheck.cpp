#include "stpch.h"
#include "CodeCheck.h"

#include "Log/Log.h"
#include "Plugins/PluginManager.h"
#include "Project/ProjectManager.h"
#include "Renderer/Style/ShaderFiles.h"
#include "Scripting/ScriptBuild.h"

#include <atomic>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

namespace Lunex::CodeCheck {

	namespace {
		namespace fs = std::filesystem;

		std::string Read(const fs::path& path) {
			std::ifstream in(path, std::ios::binary);
			std::ostringstream text;
			text << in.rdbuf();
			return text.str();
		}

		std::string Utf8(const fs::path& path) {
			const auto text = path.u8string();
			return std::string(text.begin(), text.end());
		}

		// (with the macro, or with the three functions written out)
		bool IsScript(const std::string& code) { return code.find("LUNEX_REGISTER_SCRIPT") != std::string::npos || code.find("Lunex_CreateModule") != std::string::npos; }

		struct Sources { std::vector<fs::path> Scripts, Shaders; };

		// Scripts: the files that register one, outside the plugins (which are made of several files each)
		Sources Gather(const fs::path& assets) {
			Sources found;
			std::error_code error;
			for (fs::recursive_directory_iterator it(assets, fs::directory_options::skip_permission_denied, error), end; it != end && !error; it.increment(error)) {
				const std::string name = Utf8(it->path().filename());
				if (it->is_directory(error)) {
					if (name == "bin" || name == "bin-int" || (name == "Plugins" && it.depth() == 0)) it.disable_recursion_pending();
					continue;
				}
				const std::string extension = Utf8(it->path().extension());
				if (extension == ".lushader") found.Shaders.push_back(it->path());
				else if (extension == ".cpp" && IsScript(Read(it->path()))) found.Scripts.push_back(it->path());
			}
			return found;
		}

		int Print(const std::vector<std::string>& errors, const std::vector<std::string>& warnings) {
			for (const std::string& w : warnings) std::printf("%s\n", w.c_str());
			for (const std::string& e : errors) std::printf("%s\n", e.c_str());
			return static_cast<int>(errors.size());
		}
	}

	bool IsCommandLineRequest(int argc, char** argv) {
		for (int i = 1; i < argc; i++) if (argv[i] && std::strcmp(argv[i], "--check-code") == 0) return true;
		return false;
	}

	int RunFromCommandLine(int argc, char** argv) {
		fs::path file;
		bool all = false;
		for (int i = 1; i < argc; i++) {
			const std::string arg = argv[i] ? argv[i] : "";
			if (arg == "--check-code" && i + 1 < argc) file = argv[++i];
			else if (arg == "--all") all = true;
		}
		std::error_code error;
		if (file.empty() || !fs::exists(file, error)) { std::printf("Usage: Lunex-Editor --check-code <project.lunex> [--all]\n"); return 2; }
		// (the log would tell the same with other words before the file, which the Error List does not understand)
		Log::GetCoreLogger()->set_level(spdlog::level::off);
		const Ref<Project> project = ProjectManager::Load(fs::absolute(file));
		if (!project) { std::printf("%s: error: it is not a project\n", Utf8(file).c_str()); return 1; }
		const fs::path assets = project->GetAssetDirectory();
		const Sources sources = Gather(assets);

		if (all) for (const fs::path& script : sources.Scripts)
			if (const fs::path dll = ScriptBuild::GetDllPath(script); fs::exists(dll, error)) fs::last_write_time(dll, fs::file_time_type{}, error);
		std::vector<fs::path> work;
		for (const fs::path& script : sources.Scripts) if (ScriptBuild::NeedsCompile(script)) work.push_back(script);

		std::atomic<size_t> next = 0;
		{
			std::vector<std::jthread> threads;
			for (size_t i = 0; i < std::min<size_t>(work.size(), std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u)); i++)
				threads.emplace_back([&] { std::string dll; for (size_t one; (one = next++) < work.size();) ScriptBuild::Compile(work[one], dll); });
		}
		int wrong = 0;
		for (const fs::path& script : work) {
			const ScriptBuildStatus status = ScriptBuild::GetStatus(script);
			std::printf("%s\n", Utf8(script.filename()).c_str());
			wrong += Print(status.Errors, status.Warnings);
		}
		for (const Plugins::PluginInfo& plugin : Plugins::CompileAll(assets)) {
			if (!plugin.Errors.empty()) std::printf("Plugin %s\n", plugin.Name.c_str());
			wrong += Print(plugin.Errors, {});
		}
		for (const fs::path& shader : sources.Shaders) {
			for (const ShaderMessage& e : ShaderFiles::Check(Read(shader)).Errors) {
				std::printf("%s(%d): error: %s\n", Utf8(shader).c_str(), std::max(e.Line, 1), e.Text.c_str());
				wrong++;
			}
		}
		if (wrong == 0) std::printf("All right: %d scripts (%d compiled now), %d shaders\n", static_cast<int>(sources.Scripts.size()), static_cast<int>(work.size()), static_cast<int>(sources.Shaders.size()));
		std::fflush(stdout);
		return wrong == 0 ? 0 : 1;
	}

}
