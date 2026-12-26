#include "stpch.h"
#include "ProjectLauncherPanel.h"
#include "UI/Controls/ContextMenu.h"

#include "../UI/LunexUI.h"
#include "Log/Log.h"
#include "Project/ProjectThumbnail.h"
#include "Utils/PlatformUtils.h"
#include "Core/Application.h"
#include "ContentBrowser/AssetFileOperations.h"
#include "ImGui/ImGuiLayer.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		ImVec4 Accent()      { return UI::Colors::Primary().ToImVec4(); }
		ImVec4 AccentHover() { return UI::Colors::PrimaryHover().ToImVec4(); }
		ImVec4 TextMuted()   { return UI::Colors::TextSecondary().ToImVec4(); }

		std::string FormatTime(std::time_t t) {
			if (t <= 0) return "";
			std::tm tm{};
			localtime_s(&tm, &t);
			char buf[64];
			std::strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M", &tm);
			return buf;
		}

		bool ContainsCaseInsensitive(const std::string& haystack, const char* needle) {
			if (!needle || !*needle) return true;
			std::string h = haystack, n = needle;
			std::transform(h.begin(), h.end(), h.begin(), ::tolower);
			std::transform(n.begin(), n.end(), n.begin(), ::tolower);
			return h.find(n) != std::string::npos;
		}

		// Large accent-colored button used in the side bar / footer
		bool AccentButton(const char* label, const ImVec2& size) {
			ImGui::PushStyleColor(ImGuiCol_Button, Accent());
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, UI::Colors::PrimaryActive().ToImVec4());
			ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::BgDark().ToImVec4());
			bool pressed = ImGui::Button(label, size);
			ImGui::PopStyleColor(4);
			return pressed;
		}
	}

	static void Heading(const char* text) {
		ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, ImGui::GetStyle().FontSizeBase * 1.5f);
		ImGui::TextUnformatted(text);
		ImGui::PopFont();
	}

	// Recent entries are stored as "<unix time>|<path>"
	struct RecentLine { std::time_t Time = 0; std::filesystem::path Path; };

	static std::vector<RecentLine> s_RecentLines;

	ProjectLauncherPanel::ProjectLauncherPanel() {
		LoadRecent();
	}

	std::filesystem::path ProjectLauncherPanel::GetRecentFilePath() {
		std::filesystem::path base;
		char* appData = nullptr;
		size_t len = 0;
		if (_dupenv_s(&appData, &len, "APPDATA") == 0 && appData) {
			base = std::filesystem::path(appData) / "Lunex";
			free(appData);
		}
		else {
			base = std::filesystem::current_path();
		}
		return base / "RecentProjects.txt";
	}

	void ProjectLauncherPanel::LoadRecent() {
		s_RecentLines.clear();
		std::ifstream in(GetRecentFilePath());
		std::string line;
		while (std::getline(in, line)) {
			if (line.empty()) continue;
			RecentLine r;
			auto sep = line.find('|');
			if (sep != std::string::npos) {
				r.Time = static_cast<std::time_t>(std::strtoll(line.substr(0, sep).c_str(), nullptr, 10));
				r.Path = line.substr(sep + 1);
			}
			else {
				r.Path = line;
			}
			s_RecentLines.push_back(r);
		}
		RefreshRecentInfo();
	}

	void ProjectLauncherPanel::SaveRecent() const {
		auto file = GetRecentFilePath();
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		std::ofstream out(file, std::ios::trunc);
		for (const auto& r : s_RecentLines) {
			out << static_cast<long long>(r.Time) << "|" << r.Path.string() << "\n";
		}
	}

	void ProjectLauncherPanel::RefreshRecentInfo() {
		m_Recent.clear();
		for (const auto& r : s_RecentLines) {
			RecentProject p;
			p.ProjectFile = r.Path;
			p.Exists = std::filesystem::exists(r.Path);
			// Project name = folder that contains the project file
			p.Name = r.Path.parent_path().filename().string();
			if (p.Name.empty()) p.Name = r.Path.stem().string();
			p.LastOpened = FormatTime(r.Time);
			m_Recent.push_back(p);
		}
		ReadGitStates();
		if (m_Selected >= static_cast<int>(m_Recent.size())) m_Selected = -1;
	}

	std::vector<std::filesystem::path> ProjectLauncherPanel::GetRecentProjects() const {
		std::vector<std::filesystem::path> projects;
		std::error_code error;
		for (const RecentProject& project : m_Recent) if (std::filesystem::exists(project.ProjectFile, error)) projects.push_back(project.ProjectFile);
		return projects;
	}

	void ProjectLauncherPanel::AddRecentProject(const std::filesystem::path& projectFile) {
		std::error_code ec;
		std::filesystem::path abs = std::filesystem::weakly_canonical(projectFile, ec);
		if (ec) abs = projectFile;

		s_RecentLines.erase(std::remove_if(s_RecentLines.begin(), s_RecentLines.end(),
			[&](const RecentLine& r) {
				std::error_code e2;
				return std::filesystem::equivalent(r.Path, abs, e2) || r.Path == abs;
			}), s_RecentLines.end());

		RecentLine entry;
		entry.Time = std::time(nullptr);
		entry.Path = abs;
		s_RecentLines.insert(s_RecentLines.begin(), entry);
		if (s_RecentLines.size() > MaxRecent) s_RecentLines.resize(MaxRecent);

		SaveRecent();
		RefreshRecentInfo();
	}

	void ProjectLauncherPanel::RemoveRecent(size_t index) {
		if (index >= s_RecentLines.size()) return;
		s_RecentLines.erase(s_RecentLines.begin() + index);
		SaveRecent();
		RefreshRecentInfo();
		m_Selected = -1;
	}

	// ============================================================================
	// THUMBNAILS / VERSIONS
	// ============================================================================

	Ref<Texture2D> ProjectLauncherPanel::GetThumbnail(const std::filesystem::path& projectFile) {
		const auto path = ProjectThumbnail::GetPath(projectFile.parent_path());
		auto& entry = m_Thumbnails[path.string()];
		std::error_code ec;
		if (!std::filesystem::exists(path, ec)) { entry = {}; entry.Missing = true; return nullptr; }
		auto time = std::filesystem::last_write_time(path, ec);
		if (!entry.Texture || entry.Time != time) {
			entry.Texture = Texture2D::Create(path.string());
			entry.Time = time;
		}
		return (entry.Texture && entry.Texture->IsLoaded()) ? entry.Texture : nullptr;
	}

	void ProjectLauncherPanel::RefreshVersions() {
		m_Versions.clear();
		m_VersionsProject.clear();
		if (m_Selected < 0 || m_Selected >= static_cast<int>(m_Recent.size()) || !m_Recent[m_Selected].Exists) return;
		m_VersionsProject = m_Recent[m_Selected].ProjectFile;
		m_Versions = ProjectVersioning::CreateProvider(m_VersionsProject)->List();
	}

	// ============================================================================
	// VERSION CONTROL
	// ============================================================================

	void ProjectLauncherPanel::SelectGitProject() {
		if (m_Selected < 0 && !m_Recent.empty()) m_Selected = 0;
		if (m_Selected < 0 || m_Selected >= static_cast<int>(m_Recent.size()) || !m_Recent[m_Selected].Exists) return;
		const auto& p = m_Recent[m_Selected];
		m_Git.SetProject(p.ProjectFile.parent_path(), p.Name);
		m_Git.UnsavedHint = p.ProjectFile == m_EditorProject ? m_UnsavedHint : std::string();
		m_Git.OnFilesChanged = [this, file = p.ProjectFile] { if (file == m_EditorProject) m_ReloadEditor = true; };
		m_Git.Refresh();
	}

	void ProjectLauncherPanel::OpenVersionControl(const std::filesystem::path& projectFile, const std::string& unsavedHint) {
		AddRecentProject(projectFile);
		m_IsOpen = true;
		m_CommandLineChecked = true;
		m_Section = Section::Git;
		m_Selected = 0;
		m_EditorProject = m_Recent.empty() ? projectFile : m_Recent[0].ProjectFile;
		m_UnsavedHint = unsavedHint;
		m_ReloadEditor = false;
		m_Thumbnails.clear();
		SelectGitProject();
	}

	void ProjectLauncherPanel::DrawGitSection() {
		const bool hasProject = m_Selected >= 0 && m_Selected < static_cast<int>(m_Recent.size()) && m_Recent[m_Selected].Exists;
		if (!hasProject) {
			ImGui::SetCursorPos(ImVec2(32.0f, 24.0f));
			ImGui::TextColored(TextMuted(), "Choose a project on the left.");
			return;
		}
		m_Git.Draw();
	}

	// ============================================================================
	// UI
	// ============================================================================

	void ProjectLauncherPanel::OnImGuiRender() {
		if (!m_IsOpen) return;

		// A project file given on the command line opens directly, as if its card was clicked
		if (!m_CommandLineChecked) {
			m_CommandLineChecked = true;
			const auto args = Application::Get().GetCommandLineArgs();
			if (args.Count > 1 && m_OnOpenProject) {
				const std::filesystem::path path = args[1];
				std::ifstream in(path);
				std::string firstLine;
				std::getline(in, firstLine);
				if (path.extension() == ".lunex" && firstLine.rfind("Project", 0) == 0) {
					LNX_LOG_INFO("Opening project from command line: {0}", path.string());
					m_OnOpenProject(path);
					return;
				}
			}
		}

		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->WorkPos);
		ImGui::SetNextWindowSize(vp->WorkSize);
		ImGui::SetNextWindowViewport(vp->ID);

		ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, UI::Colors::BgDark().ToImVec4());
		bool visible = ImGui::Begin("##ProjectLauncher", nullptr, flags);
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(2);

		if (!visible) { ImGui::End(); return; }

		if (ImGui::IsWindowAppearing()) ImGui::SetWindowFocus();
		if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
			ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

		const float headerH = 64.0f;
		const float sidebarW = 230.0f;
		const float footerH = 56.0f;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImVec2 origin = ImGui::GetWindowPos();
		ImVec2 size = ImGui::GetWindowSize();

		// ---------------- Header ----------------
		dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + headerH),
			ImGui::GetColorU32(UI::Colors::BgDark().Darker(0.03f).ToImVec4()));
		dl->AddRectFilled(ImVec2(origin.x, origin.y + headerH - 2.0f), ImVec2(origin.x + size.x, origin.y + headerH),
			ImGui::GetColorU32(Accent()));
		ImGui::SetCursorPos(ImVec2(24.0f, 14.0f));
		ImGui::SetWindowFontScale(1.6f);
		ImGui::TextUnformatted("LUNEX");
		ImGui::SetWindowFontScale(1.0f);
		ImGui::SameLine();
		ImGui::SetCursorPosY(24.0f);
		ImGui::TextColored(TextMuted(), "  Project Browser");

		// ---------------- Sidebar ----------------
		ImGui::SetCursorPos(ImVec2(0.0f, headerH));
		DrawSidebar(sidebarW, size.y - headerH);

		// ---------------- Content ----------------
		int openRequest = -1;
		int removeRequest = -1;
		const bool hasFooter = m_Section == Section::Projects;
		ImGui::SetCursorPos(ImVec2(sidebarW, headerH));
		ImGui::BeginChild("##LauncherContent", ImVec2(size.x - sidebarW, size.y - headerH - (hasFooter ? footerH : 0.0f)), false);
		switch (m_Section) {
			case Section::Projects: DrawProjectsSection(openRequest, removeRequest); break;
			case Section::Create:   DrawCreateSection(); break;
			case Section::Clone:    DrawCloneSection(); break;
			case Section::Git:      DrawGitSection(); break;
			case Section::Versions: DrawVersionsSection(); break;
		}
		ImGui::EndChild();

		// ---------------- Footer (projects) ----------------
		if (hasFooter) {
			ImGui::SetCursorPos(ImVec2(sidebarW, size.y - footerH));
			ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgMedium().ToImVec4());
			ImGui::BeginChild("##LauncherFooter", ImVec2(size.x - sidebarW, footerH), false);
			ImGui::SetCursorPos(ImVec2(24.0f, 16.0f));
			if (m_Selected >= 0 && m_Selected < static_cast<int>(m_Recent.size()))
				ImGui::TextColored(TextMuted(), "%s", m_Recent[m_Selected].ProjectFile.string().c_str());

			float right = ImGui::GetWindowWidth() - 24.0f;
			ImGui::SetCursorPos(ImVec2(right - 150.0f - 8.0f - 190.0f, 12.0f));
			if (ImGui::Button("Continue without project", ImVec2(190.0f, 32.0f))) Close();
			ImGui::SetCursorPos(ImVec2(right - 150.0f, 12.0f));
			bool canOpen = m_Selected >= 0 && m_Selected < static_cast<int>(m_Recent.size()) && m_Recent[m_Selected].Exists;
			ImGui::BeginDisabled(!canOpen);
			if (AccentButton("Open", ImVec2(150.0f, 32.0f))) openRequest = m_Selected;
			ImGui::EndDisabled();
			ImGui::EndChild();
			ImGui::PopStyleColor();
		}

		ImGui::End();

		// Deferred actions (after End so callbacks can safely open other windows)
		if (removeRequest >= 0) {
			RemoveRecent(static_cast<size_t>(removeRequest));
		}
		else if (openRequest >= 0 && openRequest < static_cast<int>(m_Recent.size()) && m_OnOpenProject) {
			auto path = m_Recent[openRequest].ProjectFile;
			m_OnOpenProject(path);
		}
	}

	void ProjectLauncherPanel::DrawSidebar(float width, float height) {
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgMedium().ToImVec4());
		ImGui::BeginChild("##LauncherSidebar", ImVec2(width, height), false);
		ImGui::SetCursorPos(ImVec2(16.0f, 20.0f));
		ImGui::BeginGroup();
		const float w = width - 32.0f;

		auto navItem = [&](const char* label, Section section) {
			const bool active = m_Section == section;
			ImVec2 p = ImGui::GetCursorScreenPos();
			ImGui::PushStyleColor(ImGuiCol_Button, active ? UI::Colors::BgHover().ToImVec4() : ImVec4(0, 0, 0, 0));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UI::Colors::BgLight().ToImVec4());
			ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
			if (ImGui::Button(label, ImVec2(w, 32.0f))) {
				m_Section = section;
				if (section == Section::Versions) RefreshVersions();
				if (section == Section::Git) SelectGitProject();
				if (section == Section::Projects) ReadGitStates();   // they may have changed in Version Control
				m_CreateError.clear();
			}
			ImGui::PopStyleVar();
			ImGui::PopStyleColor(2);
			if (active)
				ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 3.0f, p.y + 32.0f), ImGui::GetColorU32(Accent()));
		};

		ImGui::TextColored(TextMuted(), "PROJECTS");
		ImGui::Dummy(ImVec2(0, 6));
		navItem("   All Projects", Section::Projects);
		navItem("   New Project", Section::Create);
		navItem(m_Clone.IsCloning() ? "   Cloning..." : "   Clone from Git", Section::Clone);
		ImGui::Dummy(ImVec2(0, 10));
		ImGui::TextColored(TextMuted(), "HISTORY");
		ImGui::Dummy(ImVec2(0, 6));
		navItem("   Version Control", Section::Git);
		navItem("   Local Snapshots", Section::Versions);

		// Which project the history is of
		if (m_Section == Section::Git || m_Section == Section::Versions) {
			ImGui::Dummy(ImVec2(0, 10));
			ImGui::TextColored(TextMuted(), "PROJECT");
			ImGui::SetNextItemWidth(w);
			const bool valid = m_Selected >= 0 && m_Selected < static_cast<int>(m_Recent.size());
			if (ImGui::BeginCombo("##gitproject", valid ? m_Recent[m_Selected].Name.c_str() : "Choose...")) {
				for (int i = 0; i < static_cast<int>(m_Recent.size()); i++) {
					if (!m_Recent[i].Exists) continue;
					ImGui::PushID(i);
					if (ImGui::Selectable(m_Recent[i].Name.c_str(), i == m_Selected)) { m_Selected = i; if (m_Section == Section::Git) SelectGitProject(); else RefreshVersions(); }
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
		}
		// Opened from the editor
		if (!m_EditorProject.empty()) {
			ImGui::Dummy(ImVec2(0, 10));
			if (AccentButton(m_ReloadEditor ? "Reload project" : "Back to the editor", ImVec2(w, 34.0f))) {
				const auto project = m_EditorProject;
				const bool reload = m_ReloadEditor;
				m_EditorProject.clear();
				m_ReloadEditor = false;
				Close();
				if (reload && m_OnOpenProject) m_OnOpenProject(project);
			}
		}

		ImGui::Dummy(ImVec2(0, 18));
		if (ImGui::Button("Open Project...", ImVec2(w, 32.0f)) && m_OnBrowseProject) m_OnBrowseProject();

		ImGui::EndGroup();
		ImGui::EndChild();
		ImGui::PopStyleColor();
	}

	// ============================================================================
	// PROJECTS
	// ============================================================================

	void ProjectLauncherPanel::ReadGitStates() {
		if (m_GitStates.valid()) return;   // already reading
		std::vector<std::filesystem::path> files;
		for (const RecentProject& p : m_Recent) if (p.Exists) files.push_back(p.ProjectFile);
		m_GitStates = std::async(std::launch::async, [files] {
			std::map<std::string, GitSummary> states;
			for (const auto& file : files) states[file.string()] = GitRepository(file.parent_path()).ReadSummary();
			return states;
		});
	}

	void ProjectLauncherPanel::TakeGitStates() {
		if (!m_GitStates.valid() || m_GitStates.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
		const auto states = m_GitStates.get();
		for (RecentProject& p : m_Recent)
			if (auto it = states.find(p.ProjectFile.string()); it != states.end()) p.Git = it->second;
	}

	void ProjectLauncherPanel::DrawCard(int index, ImVec2 size, int& openRequest, int& removeRequest) {
		const RecentProject& p = m_Recent[index];
		const float round = 6.0f, line = ImGui::GetTextLineHeight();
		const float thumbH = std::floor(size.x * 9.0f / 16.0f);

		ImGui::PushID(index);
		const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + size.x, min.y + size.y);
		if (ImGui::InvisibleButton("##card", size)) m_Selected = index;
		const bool hovered = ImGui::IsItemHovered(), selected = m_Selected == index;
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && p.Exists) openRequest = index;

		if (UI::ContextMenu::BeginForLastItem("##cardctx")) {
			namespace Menu = UI::ContextMenu;
			if (Menu::Item("Open", UI::Icon::FolderOpen, nullptr, p.Exists)) openRequest = index;
			if (Menu::Item("Show in Explorer", UI::Icon::Folder, nullptr, p.Exists)) AssetFiles::ShowInExplorer(p.ProjectFile, true);
			ImGui::Separator();
			if (Menu::Item("Version control...", UI::Icon::Branch, nullptr, p.Exists)) { m_Selected = index; m_Section = Section::Git; SelectGitProject(); }
			if (Menu::Item("Local snapshots...", UI::Icon::History, nullptr, p.Exists)) { m_Selected = index; m_Section = Section::Versions; RefreshVersions(); }
			ImGui::Separator();
			if (Menu::DangerItem("Remove from list", UI::Icon::Close)) removeRequest = index;
			Menu::End();
		}
		else if (hovered) ImGui::SetTooltip("%s", p.ProjectFile.string().c_str());

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(min, max, (selected || hovered ? UI::Colors::BgHover() : UI::Colors::BgCard()).ToImU32(), round);

		// What its camera saw last, or its initial
		const ImVec2 thumbMax(max.x, min.y + thumbH);
		dl->AddRectFilled(min, thumbMax, UI::Colors::BgDark().ToImU32(), round, ImDrawFlags_RoundCornersTop);
		if (Ref<Texture2D> thumb = p.Exists ? GetThumbnail(p.ProjectFile) : nullptr) {
			// It fills the place, cut where it does not fit (rows are bottom up)
			const float image = static_cast<float>(thumb->GetWidth()) / std::max(1u, thumb->GetHeight()), box = size.x / thumbH;
			ImVec2 uv0(0, 0), uv1(1, 1);
			if (image > box) { const float f = box / image; uv0.x = 0.5f - f * 0.5f; uv1.x = 0.5f + f * 0.5f; }
			else { const float f = image / box; uv0.y = 0.5f - f * 0.5f; uv1.y = 0.5f + f * 0.5f; }
			dl->AddImageRounded((ImTextureID)(intptr_t)thumb->GetRendererID(), min, thumbMax, ImVec2(uv0.x, 1.0f - uv0.y), ImVec2(uv1.x, 1.0f - uv1.y),
				p.Exists ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 90), round, ImDrawFlags_RoundCornersTop);
		}
		else {
			const char initial[2] = { p.Name.empty() ? '?' : static_cast<char>(::toupper(static_cast<unsigned char>(p.Name[0]))), 0 };
			ImFont* font = ImGui::GetFont();
			const float big = ImGui::GetFontSize() * 3.0f;
			const ImVec2 ts = font->CalcTextSizeA(big, FLT_MAX, 0.0f, initial);
			dl->AddText(font, big, ImVec2((min.x + max.x - ts.x) * 0.5f, (min.y + thumbMax.y - ts.y) * 0.5f),
				(p.Exists ? UI::Colors::Primary() : UI::Colors::TextDisabled()).ToImU32(), initial);
		}

		// Name, and what git says or when it was open
		dl->PushClipRect(min, ImVec2(max.x - 10.0f, max.y), true);
		const float x = min.x + 12.0f;
		float y = thumbMax.y + 10.0f;
		dl->AddText(ImVec2(x, y), (p.Exists ? UI::Colors::TextPrimary() : UI::Colors::TextDisabled()).ToImU32(), p.Name.c_str());
		y += line + 5.0f;
		const std::string when = p.Exists ? p.LastOpened : "Missing on disk";
		dl->AddText(ImVec2(x, y), (p.Exists ? UI::Colors::TextSecondary() : UI::Colors::Danger()).ToImU32(), when.c_str());
		y += line + 7.0f;
		if (p.Git.Repository) {
			float at = x;
			auto chip = [&](const std::string& text, const UI::Color& color) {
				const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
				dl->AddRectFilled(ImVec2(at, y), ImVec2(at + ts.x + 14.0f, y + ts.y + 6.0f), color.WithAlpha(0.16f).ToImU32(), 4.0f);
				dl->AddText(ImVec2(at + 7.0f, y + 3.0f), color.ToImU32(), text.c_str());
				at += ts.x + 20.0f;
			};
			chip(p.Git.Branch.empty() ? "no branch" : p.Git.Branch, UI::Colors::Info());
			if (p.Git.Changes > 0) chip(std::to_string(p.Git.Changes) + (p.Git.Changes == 1 ? " change" : " changes"), UI::Colors::Warning());
			if (p.Git.Ahead > 0) chip(std::to_string(p.Git.Ahead) + " to push", UI::Colors::Success());
			if (p.Git.Behind > 0) chip(std::to_string(p.Git.Behind) + " to pull", UI::Colors::Primary());
		}
		dl->PopClipRect();
		if (selected) dl->AddRect(min, max, UI::Colors::Primary().ToImU32(), round, 0, 2.0f);
		ImGui::PopID();
	}

	void ProjectLauncherPanel::DrawProjectsSection(int& openRequest, int& removeRequest) {
		TakeGitStates();
		const float margin = 32.0f, gap = 20.0f;
		const float inside = ImGui::GetContentRegionAvail().x - margin * 2.0f;
		ImGui::SetCursorPos(ImVec2(margin, 26.0f));
		Heading("Projects");
		const float searchW = std::min(300.0f, inside * 0.4f);
		ImGui::SameLine();
		ImGui::SetCursorPosX(std::max(margin + 160.0f, margin + inside - searchW));
		ImGui::SetNextItemWidth(searchW);
		ImGui::InputTextWithHint("##LauncherFilter", "Search projects...", m_Filter, sizeof(m_Filter));
		ImGui::Dummy(ImVec2(0, 14));

		// Cards as wide as the window lets them be
		const int columns = std::max(1, static_cast<int>((inside + gap) / (260.0f + gap)));
		const float width = std::min(360.0f, std::floor((inside - gap * (columns - 1)) / columns));
		const ImVec2 card(width, std::floor(width * 9.0f / 16.0f) + ImGui::GetTextLineHeight() * 3.0f + 40.0f);

		int shown = 0;
		auto place = [&] {
			if (shown % columns == 0) { if (shown > 0) ImGui::Dummy(ImVec2(0, gap - ImGui::GetStyle().ItemSpacing.y * 2.0f)); ImGui::SetCursorPosX(margin); }
			else ImGui::SameLine(0.0f, gap);
			shown++;
		};
		for (int i = 0; i < static_cast<int>(m_Recent.size()); i++) {
			if (!ContainsCaseInsensitive(m_Recent[i].Name, m_Filter) && !ContainsCaseInsensitive(m_Recent[i].ProjectFile.string(), m_Filter)) continue;
			place();
			DrawCard(i, card, openRequest, removeRequest);
		}
		if (m_Filter[0] == '\0') {   // the last one: another project
			place();
			const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + card.x, min.y + card.y);
			if (ImGui::InvisibleButton("##newcard", card)) m_Section = Section::Create;
			const UI::Color color = ImGui::IsItemHovered() ? UI::Colors::Primary() : UI::Colors::TextMuted();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRect(min, max, color.WithAlpha(0.6f).ToImU32(), 6.0f, 0, 1.5f);
			const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f - 12.0f);
			dl->AddLine(ImVec2(center.x - 14, center.y), ImVec2(center.x + 14, center.y), color.ToImU32(), 2.5f);
			dl->AddLine(ImVec2(center.x, center.y - 14), ImVec2(center.x, center.y + 14), color.ToImU32(), 2.5f);
			const ImVec2 ts = ImGui::CalcTextSize("New project");
			dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y + 26.0f), color.ToImU32(), "New project");
		}
		else if (shown == 0) { ImGui::SetCursorPosX(margin); ImGui::TextColored(TextMuted(), "No project is called like that."); }
		ImGui::Dummy(ImVec2(0, 24));
	}

	// ============================================================================
	// NEW PROJECT, CLONE
	// ============================================================================

	static std::string DefaultLocation() {
		std::string location;
		char* profile = nullptr;
		size_t len = 0;
		if (_dupenv_s(&profile, &len, "USERPROFILE") == 0 && profile) {
			location = (std::filesystem::path(profile) / "Documents" / "LunexProjects").string();
			free(profile);
		}
		return location;
	}

	void ProjectLauncherPanel::DrawTemplates(float width) {
		const auto& all = ProjectTemplates::All();
		const float gap = 16.0f, tileW = std::min(280.0f, (width - gap * (all.size() - 1)) / all.size());
		const float artH = std::floor(tileW * 0.5f), tileH = artH + ImGui::GetTextLineHeight() * 3.0f + 34.0f;
		for (size_t i = 0; i < all.size(); i++) {
			const ProjectTemplateInfo& info = all[i];
			if (i > 0) ImGui::SameLine(0.0f, gap);
			ImGui::PushID(static_cast<int>(i));
			const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + tileW, min.y + tileH), art(max.x, min.y + artH);
			if (ImGui::InvisibleButton(info.Name, ImVec2(tileW, tileH))) m_Template = info.Id;
			const bool selected = m_Template == info.Id, hovered = ImGui::IsItemHovered();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(min, max, (selected || hovered ? UI::Colors::BgHover() : UI::Colors::BgCard()).ToImU32(), 6.0f);

			dl->PushClipRect(min, art, true);
			const ImVec2 center((min.x + art.x) * 0.5f, (min.y + art.y) * 0.5f);
			if (info.Id == ProjectTemplate::DayAndNight) {
				// The day on one side, the night on the other
				const ImU32 day = IM_COL32(96, 156, 222, 255), dusk = IM_COL32(236, 160, 104, 255), night = IM_COL32(12, 16, 38, 255), low = IM_COL32(44, 40, 74, 255);
				dl->AddRectFilledMultiColor(min, ImVec2(center.x, art.y), day, dusk, dusk, IM_COL32(196, 214, 232, 255));
				dl->AddRectFilledMultiColor(ImVec2(center.x, min.y), art, dusk, night, low, dusk);
				dl->AddCircleFilled(ImVec2(min.x + tileW * 0.22f, min.y + artH * 0.38f), artH * 0.13f, IM_COL32(255, 244, 210, 255), 32);
				dl->AddCircleFilled(ImVec2(min.x + tileW * 0.80f, min.y + artH * 0.32f), artH * 0.09f, IM_COL32(226, 230, 240, 255), 32);
				static constexpr float kStars[][2] = { { 0.66f, 0.18f }, { 0.72f, 0.46f }, { 0.88f, 0.55f }, { 0.93f, 0.2f }, { 0.76f, 0.12f }, { 0.96f, 0.42f }, { 0.84f, 0.16f } };
				for (const auto& star : kStars) dl->AddCircleFilled(ImVec2(min.x + tileW * star[0], min.y + artH * star[1]), 1.2f, IM_COL32(255, 255, 255, 210), 8);
				dl->AddRectFilled(ImVec2(min.x, min.y + artH * 0.78f), art, IM_COL32(38, 40, 36, 255));
			}
			else {
				dl->AddRectFilled(min, art, UI::Colors::BgDark().ToImU32());
				const UI::Color line = UI::Colors::TextMuted();
				if (info.Id == ProjectTemplate::Blank) {   // the ground of the viewport
					const float horizon = min.y + artH * 0.42f;
					for (int k = -9; k <= 9; k++) dl->AddLine(ImVec2(center.x + k * 8.0f, horizon), ImVec2(center.x + k * 46.0f, art.y), line.WithAlpha(0.35f).ToImU32());
					for (int k = 0; k < 6; k++) { const float y = horizon + (art.y - horizon) * (k * k) / 25.0f; dl->AddLine(ImVec2(min.x, y), ImVec2(art.x, y), line.WithAlpha(0.35f).ToImU32()); }
				}
				else {   // a node, and what comes out of it
					const ImVec2 a(center.x - tileW * 0.26f, center.y - artH * 0.2f), b(center.x + tileW * 0.02f, center.y + artH * 0.2f), end(center.x + tileW * 0.28f, center.y);
					dl->AddRectFilled(a, b, UI::Colors::BgLight().ToImU32(), 5.0f);
					dl->AddRectFilled(a, ImVec2(b.x, a.y + 10.0f), UI::Colors::Primary().ToImU32(), 5.0f, ImDrawFlags_RoundCornersTop);
					dl->AddBezierCubic(ImVec2(b.x, center.y + 4.0f), ImVec2(b.x + 24, center.y + 4.0f), ImVec2(end.x - 24, end.y), end, UI::Colors::Primary().ToImU32(), 2.0f);
					dl->AddCircleFilled(ImVec2(b.x, center.y + 4.0f), 4.0f, UI::Colors::Primary().ToImU32());
					dl->AddCircleFilled(end, 7.0f, UI::Colors::Info().ToImU32());
				}
			}
			dl->PopClipRect();
			dl->AddText(ImVec2(min.x + 12.0f, art.y + 10.0f), UI::Colors::TextPrimary().ToImU32(), info.Name);
			dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(min.x + 12.0f, art.y + 14.0f + ImGui::GetTextLineHeight()), UI::Colors::TextSecondary().ToImU32(),
				info.Description, nullptr, tileW - 24.0f);
			if (selected) dl->AddRect(min, max, UI::Colors::Primary().ToImU32(), 6.0f, 0, 2.0f);
			ImGui::PopID();
		}
	}

	void ProjectLauncherPanel::DrawCreateSection() {
		if (m_NewLocation[0] == '\0') strncpy_s(m_NewLocation, DefaultLocation().c_str(), sizeof(m_NewLocation) - 1);

		const float width = std::min(ImGui::GetContentRegionAvail().x - 64.0f, 880.0f);
		ImGui::SetCursorPos(ImVec2(32.0f, 26.0f));
		ImGui::BeginGroup();
		Heading("New Project");
		ImGui::Dummy(ImVec2(0, 14));
		DrawTemplates(width);
		ImGui::Dummy(ImVec2(0, 18));

		const float fieldW = std::min(width, 560.0f);
		ImGui::TextColored(TextMuted(), "PROJECT NAME");
		ImGui::SetNextItemWidth(fieldW);
		ImGui::InputText("##NewName", m_NewName, sizeof(m_NewName));
		ImGui::Dummy(ImVec2(0, 8));

		ImGui::TextColored(TextMuted(), "LOCATION");
		ImGui::SetNextItemWidth(fieldW - 98.0f);
		ImGui::InputText("##NewLocation", m_NewLocation, sizeof(m_NewLocation));
		ImGui::SameLine(0.0f, 8.0f);
		if (ImGui::Button("Browse...", ImVec2(90.0f, 0))) {
			std::string folder = FileDialogs::SelectFolder();
			if (!folder.empty()) strncpy_s(m_NewLocation, folder.c_str(), sizeof(m_NewLocation) - 1);
		}

		const std::string name = m_NewName;
		const std::filesystem::path target = std::filesystem::path(m_NewLocation) / name;
		std::string error;
		if (name.empty()) error = "Enter a project name.";
		else if (name.find_first_of("\\/:*?\"<>|") != std::string::npos) error = "The name contains invalid characters.";
		else if (std::string(m_NewLocation).empty()) error = "Choose a location.";
		else if (std::filesystem::exists(target / "project.lunex")) error = "A project already exists there.";

		ImGui::Dummy(ImVec2(0, 4));
		if (error.empty()) ImGui::TextColored(TextMuted(), "%s", (target / "project.lunex").string().c_str());
		else ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "%s", error.c_str());

		ImGui::Dummy(ImVec2(0, 14));
		ImGui::BeginDisabled(!error.empty());
		if (AccentButton("Create Project", ImVec2(180.0f, 36.0f)) && m_OnCreateProject) {
			std::error_code ec;
			std::filesystem::create_directories(m_NewLocation, ec);
			m_OnCreateProject(name, std::filesystem::path(m_NewLocation), m_Template);
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(100.0f, 36.0f))) m_Section = Section::Projects;
		ImGui::EndGroup();
	}

	void ProjectLauncherPanel::DrawCloneSection() {
		m_Clone.SetLocation(DefaultLocation());
		m_Clone.OnCloned = [this](const std::filesystem::path& project) {
			AddRecentProject(project);
			m_Section = Section::Projects;
			m_Selected = 0;
			ReadGitStates();
		};
		ImGui::SetCursorPos(ImVec2(32.0f, 26.0f));
		ImGui::BeginGroup();
		Heading("Clone from Git");
		ImGui::TextColored(TextMuted(), "A project that is in GitHub or in another server, with its whole history.");
		ImGui::Dummy(ImVec2(0, 14));
		m_Clone.Draw(std::min(ImGui::GetContentRegionAvail().x - 32.0f, 560.0f));
		ImGui::EndGroup();
	}

	void ProjectLauncherPanel::DrawVersionsSection() {
		ImGui::SetCursorPos(ImVec2(32.0f, 24.0f));
		ImGui::BeginGroup();
		ImGui::SetWindowFontScale(1.3f);
		ImGui::TextUnformatted("Local Snapshots");
		ImGui::SetWindowFontScale(1.0f);

		const bool hasProject = m_Selected >= 0 && m_Selected < static_cast<int>(m_Recent.size()) && m_Recent[m_Selected].Exists;
		if (!hasProject) {
			ImGui::TextColored(TextMuted(), "Select a project in 'Projects' to see and create its versions.");
			ImGui::EndGroup();
			return;
		}
		if (m_VersionsProject != m_Recent[m_Selected].ProjectFile) RefreshVersions();

		auto provider = ProjectVersioning::CreateProvider(m_VersionsProject);
		ImGui::TextColored(TextMuted(), "%s  -  %s", m_Recent[m_Selected].Name.c_str(), provider->GetName());
		ImGui::TextColored(TextMuted(), "Snapshots copy the project content into .lunex/versions. Restoring saves the current state first.");
		ImGui::Dummy(ImVec2(0, 12));

		ImGui::SetNextItemWidth(420.0f);
		ImGui::InputTextWithHint("##SnapshotMsg", "Describe this version (e.g. 'Level 1 lighting done')", m_SnapshotMessage, sizeof(m_SnapshotMessage));
		ImGui::SameLine();
		if (AccentButton("Create Snapshot", ImVec2(150.0f, 0))) {
			ProjectVersion v;
			if (provider->Commit(m_SnapshotMessage, false, &v)) {
				m_VersionStatus = "Created " + v.ID + " (" + std::to_string(v.FileCount) + " files)";
				m_SnapshotMessage[0] = '\0';
			}
			else m_VersionStatus = "Snapshot failed (see console)";
			RefreshVersions();
		}
		if (!m_VersionStatus.empty()) ImGui::TextColored(TextMuted(), "%s", m_VersionStatus.c_str());
		ImGui::Dummy(ImVec2(0, 12));

		if (m_Versions.empty()) {
			ImGui::TextColored(TextMuted(), "No versions yet.");
		}
		else if (ImGui::BeginTable("##Versions", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp,
			ImVec2(std::min(ImGui::GetContentRegionAvail().x - 32.0f, 980.0f), 0)))
		{
			ImGui::TableSetupColumn("Date", ImGuiTableColumnFlags_WidthFixed, 140.0f);
			ImGui::TableSetupColumn("Message");
			ImGui::TableSetupColumn("Author", ImGuiTableColumnFlags_WidthFixed, 100.0f);
			ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 120.0f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 130.0f);
			ImGui::TableHeadersRow();

			std::string restoreID, deleteID;
			for (const auto& v : m_Versions) {
				ImGui::PushID(v.ID.c_str());
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); ImGui::TextUnformatted(FormatTime(static_cast<std::time_t>(v.Timestamp)).c_str());
				ImGui::TableNextColumn();
				if (v.Automatic) ImGui::TextColored(TextMuted(), "%s (auto)", v.Message.c_str());
				else ImGui::TextUnformatted(v.Message.c_str());
				ImGui::TableNextColumn(); ImGui::TextUnformatted(v.Author.c_str());
				ImGui::TableNextColumn(); ImGui::Text("%.1f MB, %u files", v.SizeBytes / (1024.0 * 1024.0), v.FileCount);
				ImGui::TableNextColumn();
				if (ImGui::SmallButton("Restore")) ImGui::OpenPopup("##ConfirmRestore");
				ImGui::SameLine();
				if (ImGui::SmallButton("Delete")) deleteID = v.ID;
				if (UI::ContextMenu::Begin("##ConfirmRestore")) {
					ImGui::Text("Restore '%s'? The current state is saved as a snapshot first.", v.Message.c_str());
					if (AccentButton("Restore", ImVec2(120, 0))) { restoreID = v.ID; ImGui::CloseCurrentPopup(); }
					ImGui::SameLine();
					if (ImGui::Button("Cancel", ImVec2(90, 0))) ImGui::CloseCurrentPopup();
					UI::ContextMenu::End();
				}
				ImGui::PopID();
			}
			ImGui::EndTable();

			if (!restoreID.empty()) {
				m_VersionStatus = provider->Restore(restoreID) ? "Restored " + restoreID : "Restore failed";
				RefreshVersions();
			}
			if (!deleteID.empty()) {
				provider->Delete(deleteID);
				RefreshVersions();
			}
		}
		ImGui::EndGroup();
	}

} // namespace Lunex
