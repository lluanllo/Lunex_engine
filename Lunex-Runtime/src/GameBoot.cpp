#include "stpch.h"
#include "GameBoot.h"

#include "Project/Export/AssetPack.h"
#include "Project/Export/GameExporter.h"
#include "Core/Platform.h"

#include <yaml-cpp/yaml.h>

#include <cstdlib>
#include <cwchar>
#include <memory>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Lunex {

	namespace fs = std::filesystem;

#ifdef _WIN32
	namespace {
		std::wstring Wide(const std::string& utf8) {
			if (utf8.empty()) return {};
			const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
			std::wstring wide(static_cast<size_t>(std::max(n, 0)), L'\0');
			if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), n);
			return wide;
		}

		// Small window while the first start (or a new build) unpacks the game, before the game's own window
		// exists: without it a big game looks like it never opened
		class UnpackWindow {
		public:
			explicit UnpackWindow(const std::string& game) : m_Game(Wide(game)) {}
			~UnpackWindow() { if (m_Window) DestroyWindow(m_Window); }

			void Update(float fraction) {
				if (!m_Window) Open();
				if (!m_Text) return;
				wchar_t text[256];
				std::swprintf(text, 256, L"Preparing %ls...  %d%%", m_Game.c_str(), static_cast<int>(fraction * 100.0f + 0.5f));
				SetWindowTextW(m_Text, text);
				MSG msg;
				while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
			}

		private:
			void Open() {
				WNDCLASSW wc{};
				wc.lpfnWndProc = DefWindowProcW;
				wc.hInstance = GetModuleHandleW(nullptr);
				wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32514));   // IDC_WAIT
				wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
				wc.lpszClassName = L"LunexUnpackWindow";
				RegisterClassW(&wc);
				constexpr int w = 460, h = 110;
				const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
				m_Window = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, m_Game.c_str(), WS_POPUP | WS_BORDER | WS_VISIBLE,
					x, y, w, h, nullptr, nullptr, wc.hInstance, nullptr);
				if (!m_Window) return;
				m_Text = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTER, 10, 42, w - 20, 24, m_Window, nullptr, wc.hInstance, nullptr);
				if (m_Text) SendMessageW(m_Text, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
			}

			std::wstring m_Game;
			HWND m_Window = nullptr;
			HWND m_Text = nullptr;
		};
	}
#else
	namespace {
		// No native window here: the progress goes to the log
		class UnpackWindow {
		public:
			explicit UnpackWindow(const std::string& game) : m_Game(game) {}
			void Update(float fraction) {
				const int percent = static_cast<int>(fraction * 100.0f + 0.5f);
				if (percent / 10 == m_Last / 10) return;
				m_Last = percent;
				LNX_LOG_INFO("Preparing {0}... {1}%", m_Game, percent);
			}
		private:
			std::string m_Game;
			int m_Last = -100;
		};
	}
#endif

	namespace {
		fs::path ExecutablePath() {
			const fs::path path = Platform::ExecutablePath();
			return path.empty() ? fs::path("Game.exe") : path;
		}

		fs::path GamesFolder() {
			const fs::path base = Platform::LocalDataDir();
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

	ApplicationCommandLineArgs GameBoot::GraphicsArgs(const ApplicationCommandLineArgs& args, const GameBoot& boot) {
		static std::vector<char*> argv;
		static char vulkan[] = "--vulkan";
		static char opengl[] = "--opengl";
		argv.assign(args.Args, args.Args + args.Count);
		if (!Flag(args, "--opengl") && !Flag(args, "--vulkan")) argv.push_back(boot.Profile.GraphicsApi == "OpenGL" ? opengl : vulkan);
		ApplicationCommandLineArgs result;
		result.Count = static_cast<int>(argv.size());
		result.Args = argv.data();
		return result;
	}

	void GameBoot::ShowError(const std::string& message) {
		LNX_LOG_ERROR("{0}", message);
#ifdef _WIN32
		MessageBoxW(nullptr, Wide(message).c_str(), L"Lunex", MB_OK | MB_ICONERROR);
#else
		std::fprintf(stderr, "Lunex: %s\n", message.c_str());
#endif
	}

	// DLSS Frame Generation has to be known before the window opens: the project's setting, or
	// --frame-generation / --no-frame-generation
	static void ReadFrameGeneration(const ApplicationCommandLineArgs& args, GameBoot& boot) {
		try {
			const YAML::Node project = YAML::LoadFile(boot.ProjectFile.string());
			const YAML::Node value = project["Project"]["PostProcessPreferences"]["FrameGeneration"];
			if (value) boot.FrameGeneration = value.as<int>();
		}
		catch (const std::exception& e) { LNX_LOG_WARN("Runtime: could not read the project's frame generation setting ({0})", e.what()); }
		if (Flag(args, "--frame-generation")) boot.FrameGeneration = 1;
		if (Flag(args, "--no-frame-generation")) boot.FrameGeneration = 0;
	}

	bool GameBoot::Prepare(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error) {
		if (!PrepareGame(args, boot, error)) return false;
		ReadFrameGeneration(args, boot);

		// What the profile decides, then the command line: the developer options only in Development
		const BuildProfile& profile = boot.Profile;
		boot.Fullscreen = Flag(args, "--fullscreen") || (profile.Fullscreen && !Flag(args, "--windowed"));
		boot.ForceWindowMode = Flag(args, "--fullscreen") || Flag(args, "--windowed");
		boot.DefaultOptions = Flag(args, "--default-options");
		if (boot.DevTools()) {
			const std::string scene = Argument(args, "--scene");
			if (!scene.empty()) boot.StartScene = scene;
			if (Flag(args, "--pathtracer")) boot.RenderEngine = "PathTracer";
			if (Flag(args, "--rasterizer")) boot.RenderEngine = "Rasterizer";
			boot.ForceRenderEngine = Flag(args, "--pathtracer") || Flag(args, "--rasterizer");
			boot.DebugDraw = Flag(args, "--debug-draw");
			boot.Exec = Argument(args, "--exec");
			boot.ShowConsole = Flag(args, "--console");
			boot.ShowStats = Flag(args, "--stats");
			const auto number = [&](const char* name) { const std::string v = Argument(args, name); return v.empty() ? 0.0f : static_cast<float>(std::atof(v.c_str())); };
			boot.NetLag = number("--net-lag");
			boot.NetJitter = number("--net-jitter");
			boot.NetLoss = number("--net-loss");
		}
		else {
			// Players get warnings and errors in the log, not every step of the game
			for (const auto& logger : { Log::GetCoreLogger(), Log::GetClientLogger() })
				if (logger) logger->set_level(spdlog::level::warn);
		}
		// Multiplayer: --host [port], --join address[:port]
		const auto port = [](const std::string& text, uint16_t fallback) { const int p = std::atoi(text.c_str()); return p > 0 && p < 65536 ? static_cast<uint16_t>(p) : fallback; };
		if (Flag(args, "--host")) {
			boot.NetHost = true;
			const std::string p = Argument(args, "--host");
			if (!p.empty() && p[0] != '-') boot.NetPort = port(p, 7777);
		}
		const std::string join = Argument(args, "--join");
		if (!join.empty() && join[0] != '-') {
			const size_t colon = join.rfind(':');
			boot.NetJoin = colon == std::string::npos ? join : join.substr(0, colon);
			if (colon != std::string::npos) boot.NetPort = port(join.substr(colon + 1), 7777);
		}
		boot.PlayerName = Argument(args, "--player");
		boot.BindAddress = Argument(args, "--bind");
		boot.QuitOnDisconnect = Flag(args, "--quit-on-disconnect");
		boot.MaxPlayers = static_cast<uint32_t>(std::max(0, std::atoi(Argument(args, "--max-players").c_str())));
		boot.SessionName = Argument(args, "--session");
		boot.MasterServer = Argument(args, "--master");
		boot.Private = Flag(args, "--private");
		boot.DiscoveryPort = port(Argument(args, "--discovery-port"), 0);
		if (Flag(args, "--join-first")) {
			const std::string seconds = Argument(args, "--join-first");
			boot.JoinFirst = !seconds.empty() && seconds[0] != '-' ? std::max(0.5f, static_cast<float>(std::atof(seconds.c_str()))) : 3.0f;
		}
		GameBuild::SetGame(profile);
		LNX_LOG_WARN("Build: profile '{0}', {1}, {2}, {3}", profile.Name, BuildConfigurationName(profile.Configuration), profile.Platform,
			Flag(args, "--opengl") ? "OpenGL" : Flag(args, "--vulkan") ? "Vulkan" : profile.GraphicsApi);
		return true;
	}

	bool GameBoot::PrepareGame(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error) {
		std::error_code ec;
		const std::string frames = Argument(args, "--frames");
		if (!frames.empty()) boot.QuitAfterFrames = static_cast<uint32_t>(std::max(1, std::atoi(frames.c_str())));
		const std::string screenshot = Argument(args, "--screenshot");
		if (!screenshot.empty()) boot.Screenshot = fs::absolute(screenshot, ec);

		// A project straight from its folder (testing the runtime without compiling a game)
		const std::string project = Argument(args, "--project");
		if (!project.empty()) {
			boot.ProjectFile = fs::absolute(project, ec);
			if (!fs::exists(boot.ProjectFile, ec)) { error = "Project not found: " + boot.ProjectFile.string(); return false; }
			boot.FromSource = true;
			const fs::path engine = GameExporter::FindEngineDirectory();
			if (engine.empty()) { error = "Run from the folder with the engine assets (Lunex-Editor)"; return false; }
			fs::current_path(engine, ec);
			boot.Title = boot.ProjectFile.parent_path().filename().string();
			const std::string name = Argument(args, "--profile");
			if (!name.empty()) {
				const BuildProfiles::List profiles = BuildProfiles::Load(boot.ProjectFile);
				const BuildProfile* found = profiles.Find(name);
				if (!found) { error = "The project has no build profile named " + name; return false; }
				boot.Profile = *found;
				if (!found->StartScene.empty()) boot.StartScene = found->StartScene;
				if (!found->RenderEngine.empty()) boot.RenderEngine = found->RenderEngine;
			}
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
		if (manifest["StartScene"]) boot.StartScene = manifest["StartScene"].as<std::string>();
		if (manifest["RenderEngine"]) boot.RenderEngine = manifest["RenderEngine"].as<std::string>();
		// Games compiled before build profiles: Development
		boot.Profile.Load(manifest["Profile"]);
		if (!manifest["Profile"]) boot.Profile.Name = "Default";

		std::string folder = GameExporter::SafeFileName(game);
		if (folder.empty()) folder = "Game";
		const fs::path destination = GamesFolder() / folder;
		const auto started = std::chrono::steady_clock::now();
		bool unpacked;
		{
			UnpackWindow window(game);
			unpacked = AssetPack::Extract(pack, destination, error, [&](float fraction, const std::string&) { window.Update(fraction); }, &boot.InUse);
		}
		if (!unpacked) return false;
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
