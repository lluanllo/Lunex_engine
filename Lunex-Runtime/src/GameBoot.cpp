#include "stpch.h"
#include "GameBoot.h"

#include "Project/Export/AssetPack.h"
#include "Project/Export/GameExporter.h"

#include <yaml-cpp/yaml.h>

#include <cstdlib>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		fs::path ExecutablePath() {
			wchar_t buffer[MAX_PATH];
			const DWORD n = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
			return n > 0 ? fs::path(std::wstring(buffer, n)) : fs::path("Game.exe");
		}

		fs::path GamesFolder() {
			char* local = nullptr;
			size_t length = 0;
			fs::path base;
			if (_dupenv_s(&local, &length, "LOCALAPPDATA") == 0 && local) base = local;
			free(local);
			if (base.empty()) return ExecutablePath().parent_path() / "GameData";
			return base / "Lunex" / "Games";
		}

		std::string Argument(const ApplicationCommandLineArgs& args, const std::string& name) {
			for (int i = 1; i + 1 < args.Count; ++i)
				if (args.Args[i] && name == args.Args[i]) return args.Args[i + 1] ? args.Args[i + 1] : "";
			return {};
		}

		bool Flag(const ApplicationCommandLineArgs& args, const std::string& name) {
			for (int i = 1; i < args.Count; ++i)
				if (args.Args[i] && name == args.Args[i]) return true;
			return false;
		}

		fs::path FindPack(const ApplicationCommandLineArgs& args) {
			const std::string asked = Argument(args, "--pack");
			if (!asked.empty()) return fs::absolute(asked);
			const fs::path exe = ExecutablePath();
			fs::path named = exe;
			named.replace_extension(AssetPack::kExtension);
			std::error_code ec;
			if (fs::exists(named, ec)) return named;
			// Renamed exe: the only pack next to it
			fs::path found;
			for (const auto& entry : fs::directory_iterator(exe.parent_path(), ec)) {
				if (entry.path().extension() != AssetPack::kExtension) continue;
				if (!found.empty()) return {};
				found = entry.path();
			}
			return found;
		}

		bool ReadManifest(const fs::path& pack, YAML::Node& manifest, std::string& error) {
			AssetPack::Contents contents;
			if (!AssetPack::ReadTable(pack, contents, error)) return false;
			for (const AssetPack::Entry& entry : contents.Entries) {
				if (entry.Path != AssetPack::kManifestEntry) continue;
				std::string text;
				if (!AssetPack::ReadEntry(pack, entry, text, error)) return false;
				try { manifest = YAML::Load(text); }
				catch (const std::exception& e) { error = std::string("Damaged game manifest: ") + e.what(); return false; }
				return true;
			}
			error = pack.string() + " has no game manifest";
			return false;
		}
	}

	ApplicationCommandLineArgs GameBoot::GraphicsArgs(const ApplicationCommandLineArgs& args) {
		static std::vector<char*> argv;
		static char vulkan[] = "--vulkan";
		argv.assign(args.Args, args.Args + args.Count);
		if (!Flag(args, "--opengl") && !Flag(args, "--vulkan")) argv.push_back(vulkan);
		ApplicationCommandLineArgs result;
		result.Count = static_cast<int>(argv.size());
		result.Args = argv.data();
		return result;
	}

	void GameBoot::ShowError(const std::string& message) {
		LNX_LOG_ERROR("{0}", message);
		const std::wstring text(message.begin(), message.end());
		MessageBoxW(nullptr, text.c_str(), L"Lunex", MB_OK | MB_ICONERROR);
	}

	bool GameBoot::Prepare(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error) {
		std::error_code ec;
		boot.StartScene = Argument(args, "--scene");
		if (Flag(args, "--pathtracer")) boot.RenderEngine = "PathTracer";
		if (Flag(args, "--rasterizer")) boot.RenderEngine = "Rasterizer";
		boot.Fullscreen = Flag(args, "--fullscreen");
		const std::string frames = Argument(args, "--frames");
		if (!frames.empty()) boot.QuitAfterFrames = static_cast<uint32_t>(std::max(1, std::atoi(frames.c_str())));
		const std::string screenshot = Argument(args, "--screenshot");
		if (!screenshot.empty()) boot.Screenshot = fs::absolute(screenshot, ec);

		// A project straight from its folder (testing the runtime without compiling a game)
		const std::string project = Argument(args, "--project");
		if (!project.empty()) {
			boot.ProjectFile = fs::absolute(project, ec);
			if (!fs::exists(boot.ProjectFile, ec)) { error = "Project not found: " + boot.ProjectFile.string(); return false; }
			const fs::path engine = GameExporter::FindEngineDirectory();
			if (engine.empty()) { error = "Run from the folder with the engine assets (Lunex-Editor)"; return false; }
			fs::current_path(engine, ec);
			boot.Title = boot.ProjectFile.parent_path().filename().string();
			return true;
		}

		const fs::path pack = FindPack(args);
		if (pack.empty() || !fs::exists(pack, ec)) {
			error = "No game found: " + ExecutablePath().stem().string() + AssetPack::kExtension + " should be next to the executable";
			return false;
		}
		YAML::Node manifest;
		if (!ReadManifest(pack, manifest, error)) return false;
		const std::string game = manifest["Game"] ? manifest["Game"].as<std::string>() : pack.stem().string();
		boot.Title = game;
		if (boot.StartScene.empty() && manifest["StartScene"]) boot.StartScene = manifest["StartScene"].as<std::string>();
		if (boot.RenderEngine.empty() && manifest["RenderEngine"]) boot.RenderEngine = manifest["RenderEngine"].as<std::string>();

		std::string folder = GameExporter::SafeFileName(game);
		if (folder.empty()) folder = "Game";
		const fs::path destination = GamesFolder() / folder;
		const auto started = std::chrono::steady_clock::now();
		if (!AssetPack::Extract(pack, destination, error)) return false;
		LNX_LOG_INFO("Game '{0}' ready in {1} ({2:.2f} s)", game, destination.string(),
			std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count());

		const std::string projectEntry = manifest["Project"] ? manifest["Project"].as<std::string>() : "Project/project.lunex";
		const std::string engineEntry = manifest["Engine"] ? manifest["Engine"].as<std::string>() : "Engine";
		boot.ProjectFile = destination / fs::u8path(projectEntry);
		if (!fs::exists(boot.ProjectFile, ec)) { error = "The game pack has no project: " + projectEntry; return false; }
		fs::current_path(destination / fs::u8path(engineEntry), ec);
		if (ec) { error = "Could not open the engine assets of the game: " + ec.message(); return false; }
		return true;
	}

}
