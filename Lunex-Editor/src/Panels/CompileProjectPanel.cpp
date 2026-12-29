#include "stpch.h"
#include "UI/UICore.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/ValueSlider.h"
#include "CompileProjectPanel.h"
#include "UI/Components/PropertyCard.h"
#include "UI/Components/Readouts.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/Controls/UIButton.h"

#include "Project/Project.h"
#include "Scripting/Runtime/GameSettings.h"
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
		ImVec4 Good() { return UI::Colors::Success().ToImVec4(); }
		constexpr float kLabelWidth = 150.0f;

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

		// A row: label on the left, the field filling the rest
		void Label(const char* label) {
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			ImGui::SameLine(kLabelWidth);
			ImGui::SetNextItemWidth(-1.0f);
		}

		bool InputString(const char* id, std::string& value, const char* hint = "", float width = -1.0f) {
			char buffer[512];
			std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
			ImGui::SetNextItemWidth(width);
			if (!ImGui::InputTextWithHint(id, hint, buffer, sizeof(buffer))) return false;
			value = buffer;
			return true;
		}

		bool Combo(const char* id, std::string& value, const std::vector<std::pair<std::string, std::string>>& options) {
			std::string preview = value;
			for (const auto& [stored, shown] : options) if (stored == value) preview = shown;
			bool changed = false;
			if (ImGui::BeginCombo(id, preview.c_str())) {
				for (const auto& [stored, shown] : options)
					if (ImGui::Selectable(shown.c_str(), stored == value)) { value = stored; changed = true; }
				ImGui::EndCombo();
			}
			return changed;
		}

		// The project file as the exporter will read it, and the profile the command line asked for
		BuildProfile CommandLineProfile(const fs::path& projectFile, const std::string& name, std::string& error) {
			const BuildProfiles::List list = BuildProfiles::Load(projectFile);
			const std::string wanted = name.empty() ? list.Selected : name;
			if (const BuildProfile* found = list.Find(wanted)) return *found;
			error = "The project has no build profile named " + wanted;
			return {};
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
			if (OnMessage) OnMessage("Build Profiles: open or save a project first", true);
			return;
		}
		m_Open = true;
		m_JustOpened = true;
		if (!m_Running) Refresh();
	}

	void CompileProjectPanel::Refresh() {
		Ref<Project> project = Project::GetActive();
		m_ProjectFile = project->GetProjectPath();
		m_ProjectName = project->GetConfig().Name;
		m_Profiles = BuildProfiles::Load(m_ProjectFile);
		// A project without the file gets it now, so what is shown is what is saved
		if (!fs::exists(BuildProfiles::FileFor(m_ProjectFile))) BuildProfiles::Save(m_ProjectFile, m_Profiles);
		m_Dirty = false;
		if (BuildProfile* selected = Selected()) std::snprintf(m_Rename, sizeof(m_Rename), "%s", selected->Name.c_str());

		m_Scenes.clear();
		m_Folders.clear();
		std::error_code ec;
		const fs::path assets = project->GetAssetDirectory();
		for (fs::recursive_directory_iterator it(assets, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
			const std::string relative = fs::relative(it->path(), assets, ec).generic_string();
			if (it->is_directory(ec)) {
				const std::string name = it->path().filename().string();
				if (name == "bin" || name == "bin-int" || name == ".git" || name == "cache") { it.disable_recursion_pending(); continue; }
				m_Folders.push_back(relative);
			}
			else if (it->is_regular_file(ec) && it->path().extension() == ".lunex") m_Scenes.push_back(relative);
		}
		std::sort(m_Scenes.begin(), m_Scenes.end());
		std::sort(m_Folders.begin(), m_Folders.end());
	}

	BuildProfile* CompileProjectPanel::Selected() {
		if (BuildProfile* found = m_Profiles.Find(m_Profiles.Selected)) return found;
		if (m_Profiles.Profiles.empty()) return nullptr;
		m_Profiles.Selected = m_Profiles.Profiles.front().Name;
		return &m_Profiles.Profiles.front();
	}

	std::string CompileProjectPanel::UniqueName(const std::string& base) const {
		if (!m_Profiles.Find(base)) return base;
		for (int i = 2;; ++i) {
			const std::string name = base + " " + std::to_string(i);
			if (!m_Profiles.Find(name)) return name;
		}
	}

	void CompileProjectPanel::Save() {
		if (m_ProjectFile.empty()) return;
		if (!BuildProfiles::Save(m_ProjectFile, m_Profiles) && OnMessage)
			OnMessage("Build Profiles: could not write " + BuildProfiles::FileFor(m_ProjectFile).string(), true);
		m_Dirty = false;
	}

	void CompileProjectPanel::Start() {
		if (m_Running) return;
		BuildProfile* profile = Selected();
		if (!profile) return;
		Join();
		if (m_Dirty) Save();
		if (m_SaveFirst && OnSaveBeforeCompile) OnSaveBeforeCompile();

		GameExportSettings settings;
		settings.Profile = *profile;
		settings.ProjectFile = m_ProjectFile;
		const std::string game = profile->GameName.empty() ? m_ProjectName : profile->GameName;
		settings.OutputDirectory = profile->OutputDirectory.empty() ? BuildProfiles::DefaultOutput(m_ProjectFile, game, profile->Name) : fs::path(profile->OutputDirectory);

		m_Running = true;
		m_Finished = false;
		m_HasResult = false;
		m_Progress = 0.0f;
		m_Step = "Starting";
		m_BuildingProfile = profile->Name;
		if (OnMessage) OnMessage("Build: " + game + " (" + profile->Name + ") -> " + settings.OutputDirectory.string(), false);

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
					OnMessage("Game compiled: " + m_Result.Executable.string() + " (" + m_BuildingProfile + ", " + std::to_string(m_Result.Files) + " files, " +
						Megabytes(m_Result.PackBytes) + ")", false);
					for (const std::string& warning : m_Result.Warnings) OnMessage("Build: " + warning, false);
				}
				else OnMessage("Build failed: " + m_Result.Error, true);
			}
			if (m_Result.Success && m_RunWhenDone) RunGame(m_Result.Executable);
			m_Open = true;
		}
		if (!m_Open) return;

		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos(center, m_JustOpened ? ImGuiCond_Always : ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		const ImVec2 screen = ImGui::GetMainViewport()->Size;
		ImGui::SetNextWindowSize(ImVec2(std::min(960.0f, screen.x * 0.9f), std::max(520.0f, screen.y * 0.82f)), ImGuiCond_Appearing);
		if (m_JustOpened) ImGui::SetNextWindowFocus();
		m_JustOpened = false;
		bool open = true;
		if (ImGui::Begin("Build Profiles", &open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
			ImGui::BeginChild("##profiles", ImVec2(220.0f, 0.0f), true);
			DrawList();
			ImGui::EndChild();
			ImGui::SameLine();
			ImGui::BeginChild("##profile", ImVec2(0.0f, 0.0f), false);
			const float barHeight = ImGui::GetFrameHeightWithSpacing() * (m_Running ? 3.6f : m_HasResult ? 4.6f : 2.4f);
			ImGui::BeginChild("##details", ImVec2(0.0f, -barHeight), false);
			if (BuildProfile* profile = Selected()) DrawProfile(*profile);
			ImGui::EndChild();
			ImGui::Separator();
			if (m_Running) DrawProgress();
			else {
				if (m_HasResult) DrawResult();
				if (const BuildProfile* profile = Selected()) DrawBuildBar(*profile);
			}
			ImGui::EndChild();
		}
		ImGui::End();
		// Edits are saved once nothing is being typed or dragged
		if (m_Dirty && !ImGui::IsAnyItemActive()) Save();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;   // closing the window does not stop a build: it reports when done
		}
	}

	void CompileProjectPanel::DrawList() {
		ImGui::TextDisabled("Profiles");
		const float line = ImGui::GetTextLineHeight(), height = line * 2.0f + 14.0f;
		for (const BuildProfile& profile : m_Profiles.Profiles) {
			ImGui::PushID(profile.Name.c_str());
			const bool selected = profile.Name == m_Profiles.Selected;
			const ImVec2 start = ImGui::GetCursorScreenPos();
			// Two lines: the name, then what the profile builds
			if (ImGui::Selectable("##profile", selected, 0, ImVec2(0.0f, height))) {
				m_Profiles.Selected = profile.Name;
				std::snprintf(m_Rename, sizeof(m_Rename), "%s", profile.Name.c_str());
				m_Dirty = true;
			}
			ImDrawList* const dl = ImGui::GetWindowDrawList();
			const ImU32 tint = ImGui::GetColorU32((profile.IsShipping() ? UI::Colors::Success() : UI::Colors::Info()).ToImVec4());
			UI::DrawIcon(dl, profile.IsShipping() ? UI::Icon::Package : UI::Icon::Console, ImVec2(start.x + 6.0f, start.y + (height - line * 1.4f) * 0.5f), line * 1.4f, tint);
			const float x = start.x + line * 1.4f + 16.0f;
			dl->AddText(ImVec2(x, start.y + 5.0f), ImGui::GetColorU32(ImGuiCol_Text), profile.Name.c_str());
			dl->AddText(ImVec2(x, start.y + line + 9.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled), (profile.Platform + ", " + profile.GraphicsApi).c_str());
			ImGui::PopID();
		}
		ImGui::Spacing();
		const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		ImGui::BeginDisabled(m_Running);
		if (ImGui::Button("+ Add", ImVec2(half, 0.0f))) {
			BuildProfile profile;
			profile.Name = UniqueName("Profile");
			m_Profiles.Profiles.push_back(profile);
			m_Profiles.Selected = profile.Name;
			std::snprintf(m_Rename, sizeof(m_Rename), "%s", profile.Name.c_str());
			m_Dirty = true;
		}
		ImGui::SameLine();
		if (ImGui::Button("Duplicate", ImVec2(half, 0.0f))) {
			if (const BuildProfile* source = Selected()) {
				BuildProfile copy = *source;
				copy.Name = UniqueName(source->Name);
				copy.OutputDirectory.clear();   // its own folder
				m_Profiles.Profiles.push_back(copy);
				m_Profiles.Selected = copy.Name;
				std::snprintf(m_Rename, sizeof(m_Rename), "%s", copy.Name.c_str());
				m_Dirty = true;
			}
		}
		ImGui::BeginDisabled(m_Profiles.Profiles.size() <= 1);
		if (ImGui::Button("Delete", ImVec2(-1.0f, 0.0f))) {
			auto& list = m_Profiles.Profiles;
			const auto at = std::find_if(list.begin(), list.end(), [&](const BuildProfile& p) { return p.Name == m_Profiles.Selected; });
			if (at != list.end()) {
				const size_t index = static_cast<size_t>(at - list.begin());
				list.erase(at);
				m_Profiles.Selected = list[std::min(index, list.size() - 1)].Name;
				std::snprintf(m_Rename, sizeof(m_Rename), "%s", m_Profiles.Selected.c_str());
				m_Dirty = true;
			}
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
	}

	void CompileProjectPanel::DrawProfile(BuildProfile& profile) {
		ImGui::BeginDisabled(m_Running);

		if (UI::BeginPropertyCard("What It Builds", { .Symbol = UI::Icon::Package })) {
			// Name: renamed when the field is left, if no other profile has it
			Label("Name");
			ImGui::InputText("##name", m_Rename, sizeof(m_Rename));
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				std::string name = m_Rename;
				while (!name.empty() && name.back() == ' ') name.pop_back();
				if (!name.empty() && name != profile.Name && !m_Profiles.Find(name)) {
					profile.Name = name;
					m_Profiles.Selected = name;
					m_Dirty = true;
				}
				std::snprintf(m_Rename, sizeof(m_Rename), "%s", profile.Name.c_str());
			}

			Label("Configuration");
			int configuration = static_cast<int>(profile.Configuration);
			const char* configurations[] = { "Development", "Shipping" };
			if (ImGui::Combo("##configuration", &configuration, configurations, 2)) {
				profile.Configuration = static_cast<BuildConfiguration>(configuration);
				m_Dirty = true;
			}
			ImGui::Indent(kLabelWidth);
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextDisabled(profile.IsShipping()
				? "For players: no console or stats, the testing options of the command line are ignored, the log keeps warnings and errors."
				: "For testing: console (F1 or `), stats (F3), --exec, --scene, --debug-draw; the full log.");
			ImGui::PopTextWrapPos();
			ImGui::Unindent(kLabelWidth);

			Label("Platform");
			m_Dirty |= Combo("##platform", profile.Platform, { { "Windows", "Windows (x64)" } });
			Label("Graphics API");
			m_Dirty |= Combo("##api", profile.GraphicsApi, { { "Vulkan", "Vulkan" }, { "OpenGL", "OpenGL" } });
			Label("Renderer");
			m_Dirty |= Combo("##renderer", profile.RenderEngine, { { "", "The project's" }, { "Rasterizer", "Rasterizer" }, { "PathTracer", "Path tracer" } });

			Label("Start scene");
			std::vector<std::pair<std::string, std::string>> scenes = { { "", "The project's" } };
			for (const std::string& scene : m_Scenes) scenes.push_back({ scene, scene });
			m_Dirty |= Combo("##scene", profile.StartScene, scenes);

			Label("Game name");
			m_Dirty |= InputString("##game", profile.GameName, m_ProjectName.c_str());

			Label("Output folder");
			const std::string game = profile.GameName.empty() ? m_ProjectName : profile.GameName;
			const std::string defaultOutput = BuildProfiles::DefaultOutput(m_ProjectFile, game, profile.Name).string();
			m_Dirty |= InputString("##output", profile.OutputDirectory, defaultOutput.c_str(), -90.0f);
			ImGui::SameLine();
			if (ImGui::Button("Browse...", ImVec2(-1.0f, 0.0f))) {
				const std::string folder = FileDialogs::SelectFolder();
				if (!folder.empty()) {
					profile.OutputDirectory = (fs::path(folder) / BuildProfiles::DefaultOutput(m_ProjectFile, game, profile.Name).filename()).string();
					m_Dirty = true;
				}
			}

			UI::EndPropertyCard();
		}

		if (UI::BeginPropertyCard("Window", { .Symbol = UI::Icon::Interface })) {
			Label("Fullscreen");
			m_Dirty |= UI::Checkbox("##fullscreen", &profile.Fullscreen);
			Label("Size");
			int size[2] = { static_cast<int>(profile.Width), static_cast<int>(profile.Height) };
			if (ImGui::InputInt2("##size", size)) {
				profile.Width = static_cast<uint32_t>(std::clamp(size[0], 0, 16384));
				profile.Height = static_cast<uint32_t>(std::clamp(size[1], 0, 16384));
				m_Dirty = true;
			}
			if (profile.Width == 0 || profile.Height == 0) {
				ImGui::Indent(kLabelWidth);
				ImGui::TextDisabled("0: the project's resolution");
				ImGui::Unindent(kLabelWidth);
			}
			Label("VSync");
			int vsync = profile.VSync + 1;
			const char* vsyncs[] = { "The project's", "Off", "On" };
			if (ImGui::Combo("##vsync", &vsync, vsyncs, 3)) { profile.VSync = vsync - 1; m_Dirty = true; }
			Label("Frame rate limit");
			if (ImGui::InputInt("##fps", &profile.FrameRateLimit, 10, 30)) { profile.FrameRateLimit = std::clamp(profile.FrameRateLimit, 0, 1000); m_Dirty = true; }
			if (profile.FrameRateLimit == 0) {
				ImGui::Indent(kLabelWidth);
				ImGui::TextDisabled("0: no limit");
				ImGui::Unindent(kLabelWidth);
			}
			UI::EndPropertyCard();
		}

		if (UI::BeginPropertyCard("Contents", { .Symbol = UI::Icon::Folder })) {
			Label("Prepared assets");
			if (ImGui::Checkbox("##cache", &profile.IncludeCache)) m_Dirty = true;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Packs the textures already compressed and the models already imported.\nThe game is bigger, and its first start does not have to make them again.");
			ImGui::SameLine();
			ImGui::TextDisabled(profile.IncludeCache ? "Bigger game, short first start" : "Smaller game, the first start prepares everything");
			ImGui::BeginDisabled(!profile.IncludeCache);
			Label("Original images");
			if (ImGui::Checkbox("##images", &profile.KeepImages)) m_Dirty = true;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Packs also the image files of the textures that go prepared.\nOnly for a game whose scripts open those files themselves.");
			ImGui::SameLine();
			ImGui::TextDisabled(profile.KeepImages ? "Every texture goes twice" : "Prepared textures go without their image");
			ImGui::EndDisabled();

			DrawExcluded(profile);
			UI::EndPropertyCard();
		}
		if (UI::BeginPropertyCard("Settings It Changes", { .Symbol = UI::Icon::Settings, .DefaultOpen = !profile.Overrides.empty() })) {
			DrawOverrides(profile);
			UI::EndPropertyCard();
		}
		ImGui::EndDisabled();
	}

	void CompileProjectPanel::DrawOverrides(BuildProfile& profile) {
		ImGui::PushTextWrapPos(0.0f);
		UI::TextWrapped("Project settings this build changes when the game starts, by path: PostProcessPreferences.EnableSSGI = false", UI::TextVariant::Muted);
		ImGui::PopTextWrapPos();
		int remove = -1;
		if (!profile.Overrides.empty() && ImGui::BeginTable("##overrides", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
			ImGui::TableSetupColumn("Setting", ImGuiTableColumnFlags_WidthStretch, 0.62f);
			ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.38f);
			ImGui::TableSetupColumn("##x", ImGuiTableColumnFlags_WidthFixed, 24.0f);
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < profile.Overrides.size(); ++i) {
				BuildSettingOverride& o = profile.Overrides[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				// Paths that name no setting of this project in red
				SettingValue current;
				const bool known = o.Path.empty() || GameSettings::Get(o.Path, current);
				if (!known) ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::Danger().ToImVec4());
				m_Dirty |= InputString("##path", o.Path, "Section.Field");
				if (!known) {
					ImGui::PopStyleColor();
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("No setting has this path");
				}
				ImGui::TableNextColumn();
				m_Dirty |= InputString("##value", o.Value, "value");
				ImGui::TableNextColumn();
				if (UI::IconButton("##remove", UI::Icon::Close, { .Size = ImGui::GetFrameHeight(), .Tooltip = "Remove" })) remove = static_cast<int>(i);
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (remove >= 0) { profile.Overrides.erase(profile.Overrides.begin() + remove); m_Dirty = true; }
		if (UI::Button("+ Setting")) { profile.Overrides.push_back({}); m_Dirty = true; }
	}

	void CompileProjectPanel::DrawExcluded(BuildProfile& profile) {
		ImGui::Spacing();
		ImGui::TextUnformatted("Folders Left Out");
		ImGui::PushTextWrapPos(0.0f);
		UI::TextWrapped("Assets this build does not take (tests, work in progress). The start scene can't be in one of them.", UI::TextVariant::Muted);
		ImGui::PopTextWrapPos();
		int remove = -1;
		for (size_t i = 0; i < profile.ExcludeFolders.size(); ++i) {
			ImGui::PushID(static_cast<int>(1000 + i));
			if (UI::IconButton("##remove", UI::Icon::Close, { .Size = ImGui::GetFrameHeight(), .Tooltip = "Remove" })) remove = static_cast<int>(i);
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(profile.ExcludeFolders[i].c_str());
			ImGui::PopID();
		}
		if (remove >= 0) { profile.ExcludeFolders.erase(profile.ExcludeFolders.begin() + remove); m_Dirty = true; }
		if (UI::Button("+ Folder")) ImGui::OpenPopup("##addfolder");
		if (UI::PickerMenu::Begin("##addfolder")) {
			if (m_Folders.empty()) ImGui::TextDisabled("The assets have no folders");
			else {
				std::vector<UI::PickerItem> items;
				for (const std::string& folder : m_Folders) {
					const bool already = std::find(profile.ExcludeFolders.begin(), profile.ExcludeFolders.end(), folder) != profile.ExcludeFolders.end();
					items.push_back({ "Folders", folder, "", UI::Icon::Folder, IM_COL32(232, 178, 72, 255), [this, &profile, &folder] {
						profile.ExcludeFolders.push_back(folder);
						m_Dirty = true;
					}, already ? "Excluded" : nullptr, !already });
				}
				UI::PickerMenu::Draw("AddExcludedFolder", "Which folder is left out?", items);
			}
			UI::PickerMenu::End();
		}
	}

	void CompileProjectPanel::DrawBuildBar(const BuildProfile& profile) {
		UI::Checkbox("Save the scene and the project first", &m_SaveFirst);
		ImGui::SameLine();
		UI::Checkbox("Run the game when it is ready", &m_RunWhenDone);
		const std::string label = "Build " + profile.Name;
		const float width = std::max(ImGui::CalcTextSize(label.c_str()).x + 40.0f, 170.0f);
		ImGui::SameLine(ImGui::GetContentRegionMax().x - width);
		ImGui::BeginDisabled(m_Scenes.empty());
		if (UI::Button(label, UI::ButtonVariant::Primary, UI::ButtonSize::Medium, UI::Size(width, 0.0f))) Start();
		ImGui::EndDisabled();
	}

	void CompileProjectPanel::DrawProgress() {
		float progress;
		std::string step;
		{
			std::scoped_lock lock(m_Lock);
			progress = m_Progress;
			step = m_Step;
		}
		ImGui::Text("Building %s...", m_BuildingProfile.c_str());
		ImGui::ProgressBar(progress, ImVec2(-1.0f, 0.0f));
		ImGui::TextWrapped("%s", step.c_str());
		UI::TextWrapped("This window can be closed: the console says when the game is ready.", UI::TextVariant::Muted);
	}

	void CompileProjectPanel::DrawResult() {
		if (m_Result.Success) {
			ImGui::TextColored(Good(), "%s is ready: %zu files, %s pack, %zu scripts, %.1f s", m_BuildingProfile.c_str(), m_Result.Files,
				Megabytes(m_Result.PackBytes).c_str(), m_Result.Scripts, m_Result.Seconds);
			ImGui::TextWrapped("%s", m_Result.Executable.string().c_str());
			for (const std::string& warning : m_Result.Warnings) UI::Note(UI::Icon::Info, UI::Colors::Warning(), warning);
			if (UI::Button("Run Game", UI::ButtonVariant::Primary, UI::ButtonSize::Medium, UI::Size(120.0f, 0.0f))) RunGame(m_Result.Executable);
			ImGui::SameLine();
			if (ImGui::Button("Open Folder", ImVec2(120.0f, 0.0f))) OpenFolder(m_Result.Executable.parent_path());
			ImGui::SameLine();
		}
		else {
			UI::Note(UI::Icon::Info, UI::Colors::Danger(), m_BuildingProfile + " could not be built\n" + m_Result.Error);
		}
		if (ImGui::Button("Dismiss", ImVec2(120.0f, 0.0f))) m_HasResult = false;
		ImGui::Separator();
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
		std::string profileName, configuration;
		for (int i = 1; i < argc; ++i) {
			const std::string arg = argv[i] ? argv[i] : "";
			const bool hasValue = i + 1 < argc && argv[i + 1];
			if (arg == "--compile-project" && hasValue) settings.ProjectFile = argv[++i];
			else if (arg == "--profile" && hasValue) profileName = argv[++i];
			else if (arg == "--configuration" && hasValue) configuration = argv[++i];
			else if (arg == "--out" && hasValue) settings.OutputDirectory = argv[++i];
			else if (arg == "--name" && hasValue) settings.GameName = argv[++i];
			else if (arg == "--scene" && hasValue) settings.StartScene = argv[++i];
			else if (arg == "--pathtracer") settings.RenderEngine = "PathTracer";
			else if (arg == "--rasterizer") settings.RenderEngine = "Rasterizer";
			else if (arg == "--runtime" && hasValue) settings.RuntimeDirectory = argv[++i];
		}
		if (settings.ProjectFile.empty()) {
			std::printf("Usage: Lunex-Editor --compile-project <project.lunex> [--profile <name>] [--out <folder>] [--name <game>] [--scene <scene>]\n"
				"                     [--pathtracer|--rasterizer] [--configuration Development|Shipping]\n");
			return 2;
		}
		settings.ProjectFile = fs::absolute(settings.ProjectFile);
		std::string error;
		settings.Profile = CommandLineProfile(settings.ProjectFile, profileName, error);
		if (!error.empty()) {
			std::printf("Compile Project failed: %s\n", error.c_str());
			return 1;
		}
		if (!configuration.empty() && !BuildConfigurationFromName(configuration, settings.Profile.Configuration)) {
			std::printf("Compile Project failed: unknown configuration %s (Development or Shipping)\n", configuration.c_str());
			return 2;
		}
		if (settings.OutputDirectory.empty()) {
			if (!settings.Profile.OutputDirectory.empty()) settings.OutputDirectory = settings.Profile.OutputDirectory;
			else {
				const std::string game = !settings.GameName.empty() ? settings.GameName : !settings.Profile.GameName.empty()
					? settings.Profile.GameName : settings.ProjectFile.parent_path().filename().string();
				settings.OutputDirectory = BuildProfiles::DefaultOutput(settings.ProjectFile, game, settings.Profile.Name);
			}
		}
		std::printf("Profile %s (%s, %s, %s)\n", settings.Profile.Name.c_str(), BuildConfigurationName(settings.Profile.Configuration),
			settings.Profile.Platform.c_str(), settings.Profile.GraphicsApi.c_str());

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
