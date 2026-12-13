#include "stpch.h"
#include "CompileProjectPanel.h"

#include "Project/Project.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <shellapi.h>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		const char* kRenderers[] = { "Rasterizer", "Path tracer" };

		fs::path DefaultOutput(const fs::path& projectFile, const std::string& game) {
			const std::string name = GameExporter::SafeFileName(game.empty() ? "Game" : game);
			return projectFile.parent_path().parent_path() / (name + "-Build");
		}

		void Copy(char* buffer, size_t size, const std::string& text) {
			std::snprintf(buffer, size, "%s", text.c_str());
		}

		void OpenFolder(const fs::path& folder) {
			ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		}

		void RunGame(const fs::path& exe) {
			ShellExecuteW(nullptr, L"open", exe.wstring().c_str(), nullptr, exe.parent_path().wstring().c_str(), SW_SHOWNORMAL);
		}

		std::string Megabytes(uint64_t bytes) {
			char text[32];
			std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
			return text;
		}
	}

	CompileProjectPanel::~CompileProjectPanel() {
		Join();
	}

	void CompileProjectPanel::Join() {
		if (m_Worker.joinable()) m_Worker.join();
	}

	void CompileProjectPanel::Open() {
		Ref<Project> project = Project::GetActive();
		if (!project || project->GetProjectPath().empty()) {
			if (OnMessage) OnMessage("Compile Project: open or save a project first", true);
			return;
		}
		m_Open = true;
		m_JustOpened = true;
		if (!m_Running) {
			m_HasResult = false;
			FillFromProject();
		}
	}

	void CompileProjectPanel::FillFromProject() {
		Ref<Project> project = Project::GetActive();
		const ProjectConfig& config = project->GetConfig();
		// Another project than last time: its own name and folder
		if (m_ProjectFile != project->GetProjectPath()) {
			m_ProjectFile = project->GetProjectPath();
			Copy(m_GameName, sizeof(m_GameName), config.Name);
			Copy(m_Output, sizeof(m_Output), DefaultOutput(m_ProjectFile, config.Name).string());
		}
		m_Renderer = RenderEngineFromName(config.RenderEngine);

		m_Scenes.clear();
		std::error_code ec;
		const fs::path assets = project->GetAssetDirectory();
		for (fs::recursive_directory_iterator it(assets, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec))
			if (it->is_regular_file(ec) && it->path().extension() == ".lunex")
				m_Scenes.push_back(fs::relative(it->path(), assets, ec).generic_string());
		std::sort(m_Scenes.begin(), m_Scenes.end());
		const std::string start = config.StartScene.generic_string();
		const auto found = std::find(m_Scenes.begin(), m_Scenes.end(), start);
		m_Scene = found != m_Scenes.end() ? static_cast<int>(found - m_Scenes.begin()) : 0;
	}

	int CompileProjectPanel::RenderEngineFromName(const std::string& name) {
		return name == "PathTracer" ? 1 : 0;
	}

	void CompileProjectPanel::Start() {
		if (m_Running) return;
		Join();
		if (m_SaveFirst && OnSaveBeforeCompile) OnSaveBeforeCompile();

		GameExportSettings settings;
		settings.ProjectFile = m_ProjectFile;
		settings.OutputDirectory = m_Output;
		settings.GameName = m_GameName;
		if (m_Scene >= 0 && m_Scene < static_cast<int>(m_Scenes.size())) settings.StartScene = m_Scenes[m_Scene];
		settings.RenderEngine = m_Renderer == 1 ? "PathTracer" : "Rasterizer";

		m_Running = true;
		m_Finished = false;
		m_HasResult = false;
		m_Progress = 0.0f;
		m_Step = "Starting";
		if (OnMessage) OnMessage("Compile Project: " + std::string(m_GameName) + " -> " + m_Output, false);

		m_Worker = std::thread([this, settings] {
			GameExportResult result = GameExporter::Export(settings, [this](float fraction, const std::string& step) {
				std::scoped_lock lock(m_Lock);
				m_Progress = fraction;
				m_Step = step;
			});
			std::scoped_lock lock(m_Lock);
			m_Result = std::move(result);
			m_Finished = true;
		});
	}

	void CompileProjectPanel::OnImGuiRender() {
		// The export finished on its thread: report it here, on the main one
		if (m_Finished.exchange(false)) {
			Join();
			m_Running = false;
			m_HasResult = true;
			if (OnMessage) {
				if (m_Result.Success) {
					OnMessage("Game compiled: " + m_Result.Executable.string() + " (" + std::to_string(m_Result.Files) + " files, " +
						Megabytes(m_Result.PackBytes) + ")", false);
					for (const std::string& warning : m_Result.Warnings) OnMessage("Compile Project: " + warning, false);
				}
				else OnMessage("Compile Project failed: " + m_Result.Error, true);
			}
			if (m_Result.Success && m_RunWhenDone) RunGame(m_Result.Executable);
			m_Open = true;
		}
		if (!m_Open) return;

		if (m_JustOpened) {
			ImGui::OpenPopup("Compile Project");
			m_JustOpened = false;
		}
		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f), ImGuiCond_Appearing);
		bool open = true;
		if (!ImGui::BeginPopupModal("Compile Project", &open, ImGuiWindowFlags_NoSavedSettings)) {
			if (!ImGui::IsPopupOpen("Compile Project")) m_Open = false;
			return;
		}
		if (m_Running) DrawProgress();
		else if (m_HasResult) DrawResult();
		else DrawForm();
		ImGui::EndPopup();
		if (!open) m_Open = false;   // closing the window does not stop an export: it reports when done
	}

	void CompileProjectPanel::DrawForm() {
		ImGui::TextWrapped("The project becomes a game: an executable and its asset pack (scenes, scripts compiled, "
			"materials, meshes, textures, sounds, shaders), in a folder that runs on any Windows machine with Vulkan.");
		ImGui::Spacing();
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::TextUnformatted("Game name");
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##name", m_GameName, sizeof(m_GameName));

		ImGui::TextUnformatted("Output folder");
		ImGui::SetNextItemWidth(-90.0f);
		ImGui::InputText("##output", m_Output, sizeof(m_Output));
		ImGui::SameLine();
		if (ImGui::Button("Browse...", ImVec2(-1.0f, 0.0f))) {
			const std::string folder = FileDialogs::SelectFolder();
			if (!folder.empty()) Copy(m_Output, sizeof(m_Output), (fs::path(folder) / (GameExporter::SafeFileName(m_GameName) + "-Build")).string());
		}

		ImGui::TextUnformatted("Start scene");
		ImGui::SetNextItemWidth(-1.0f);
		const char* preview = m_Scenes.empty() ? "(no scenes)" : m_Scenes[std::clamp(m_Scene, 0, static_cast<int>(m_Scenes.size()) - 1)].c_str();
		if (ImGui::BeginCombo("##scene", preview)) {
			for (int i = 0; i < static_cast<int>(m_Scenes.size()); ++i)
				if (ImGui::Selectable(m_Scenes[i].c_str(), i == m_Scene)) m_Scene = i;
			ImGui::EndCombo();
		}

		ImGui::TextUnformatted("Renderer at start (scripts and blueprints can switch it: Render.Engine)");
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::Combo("##renderer", &m_Renderer, kRenderers, IM_ARRAYSIZE(kRenderers));

		ImGui::Checkbox("Save the scene and the project first", &m_SaveFirst);
		ImGui::Checkbox("Run the game when it is ready", &m_RunWhenDone);

		ImGui::Spacing();
		const bool ready = m_GameName[0] != '\0' && m_Output[0] != '\0' && !m_Scenes.empty();
		ImGui::BeginDisabled(!ready);
		if (ImGui::Button("Compile", ImVec2(120.0f, 0.0f))) Start();
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) { m_Open = false; ImGui::CloseCurrentPopup(); }
	}

	void CompileProjectPanel::DrawProgress() {
		float progress;
		std::string step;
		{
			std::scoped_lock lock(m_Lock);
			progress = m_Progress;
			step = m_Step;
		}
		ImGui::Text("Compiling %s...", m_GameName);
		ImGui::ProgressBar(progress, ImVec2(-1.0f, 0.0f));
		ImGui::TextWrapped("%s", step.c_str());
		ImGui::TextDisabled("This window can be closed: the console says when the game is ready.");
	}

	void CompileProjectPanel::DrawResult() {
		if (m_Result.Success) {
			ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "%s is ready", m_GameName);
			ImGui::TextWrapped("%s", m_Result.Executable.string().c_str());
			ImGui::Text("%zu files, %s pack, %zu scripts, %.1f s", m_Result.Files, Megabytes(m_Result.PackBytes).c_str(), m_Result.Scripts, m_Result.Seconds);
			for (const std::string& warning : m_Result.Warnings) ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.0f), "%s", warning.c_str());
			ImGui::Spacing();
			if (ImGui::Button("Run game", ImVec2(120.0f, 0.0f))) RunGame(m_Result.Executable);
			ImGui::SameLine();
			if (ImGui::Button("Open folder", ImVec2(120.0f, 0.0f))) OpenFolder(m_Result.Executable.parent_path());
			ImGui::SameLine();
		}
		else {
			ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.35f, 1.0f), "The game could not be compiled");
			ImGui::TextWrapped("%s", m_Result.Error.c_str());
			ImGui::Spacing();
			if (ImGui::Button("Back", ImVec2(120.0f, 0.0f))) m_HasResult = false;
			ImGui::SameLine();
		}
		if (ImGui::Button("Close", ImVec2(120.0f, 0.0f))) { m_Open = false; m_HasResult = false; ImGui::CloseCurrentPopup(); }
	}

	// ------------------------------------------------------------------------
	// Command line
	// ------------------------------------------------------------------------

	bool CompileProjectPanel::IsCommandLineRequest(int argc, char** argv) {
		for (int i = 1; i < argc; ++i)
			if (argv[i] && std::strcmp(argv[i], "--compile-project") == 0) return true;
		return false;
	}

	int CompileProjectPanel::RunFromCommandLine(int argc, char** argv) {
		GameExportSettings settings;
		for (int i = 1; i < argc; ++i) {
			const std::string arg = argv[i] ? argv[i] : "";
			const bool hasValue = i + 1 < argc && argv[i + 1];
			if (arg == "--compile-project" && hasValue) settings.ProjectFile = argv[++i];
			else if (arg == "--out" && hasValue) settings.OutputDirectory = argv[++i];
			else if (arg == "--name" && hasValue) settings.GameName = argv[++i];
			else if (arg == "--scene" && hasValue) settings.StartScene = argv[++i];
			else if (arg == "--pathtracer") settings.RenderEngine = "PathTracer";
			else if (arg == "--rasterizer") settings.RenderEngine = "Rasterizer";
			else if (arg == "--runtime" && hasValue) settings.RuntimeDirectory = argv[++i];
		}
		if (settings.ProjectFile.empty()) {
			std::printf("Usage: Lunex-Editor --compile-project <project.lunex> [--out <folder>] [--name <game>] [--scene <scene>] [--pathtracer|--rasterizer]\n");
			return 2;
		}
		if (settings.OutputDirectory.empty()) settings.OutputDirectory = DefaultOutput(fs::absolute(settings.ProjectFile), settings.GameName.empty() ? settings.ProjectFile.parent_path().filename().string() : settings.GameName);

		int lastPercent = -1;
		const GameExportResult result = GameExporter::Export(settings, [&](float fraction, const std::string& step) {
			const int percent = static_cast<int>(fraction * 100.0f);
			if (percent / 5 != lastPercent / 5) { std::printf("[%3d%%] %s\n", percent, step.c_str()); std::fflush(stdout); }
			lastPercent = percent;
		});
		if (!result.Success) {
			std::printf("Compile Project failed: %s\n", result.Error.c_str());
			return 1;
		}
		for (const std::string& warning : result.Warnings) std::printf("Warning: %s\n", warning.c_str());
		std::printf("Game ready: %s (%zu files, %s, %zu scripts, %.1f s)\n", result.Executable.string().c_str(), result.Files,
			Megabytes(result.PackBytes).c_str(), result.Scripts, result.Seconds);
		return 0;
	}

}
