#include "stpch.h"
#include "SceneDialog.h"

#include "SceneSession.h"
#include "Panels/ContentBrowser/AssetFileOperations.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "UI/Controls/UIButton.h"
#include "UI/Controls/UIText.h"
#include "UI/Icons/Icons.h"
#include "UI/UILayout.h"
#include "Project/Project.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		constexpr const char* kExtension = ".lunex";

		float Unit() { return ImGui::GetFontSize() / 15.0f; }

		// What was typed, without the extension when it was typed too
		std::string Stem(std::string name) {
			const size_t length = std::string(kExtension).size();
			if (name.size() >= length) {
				std::string tail = name.substr(name.size() - length);
				std::transform(tail.begin(), tail.end(), tail.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (tail == kExtension) name.resize(name.size() - length);
			}
			return name;
		}

		const char* NameError(const std::string& name) {
			if (name.empty()) return "Type a name";
			if (name.find_first_of("\\/:*?\"<>|") != std::string::npos) return "A name cannot have any of \\ / : * ? \" < > |";
			if (name.back() == '.' || name.back() == ' ') return "A name cannot end with a dot or a space";
			return nullptr;
		}

		fs::path WithExtension(const std::string& chosen) {
			fs::path path(chosen);
			if (!path.empty() && path.extension() != kExtension) path += kExtension;   // else it could not be opened again
			return path;
		}

		bool DialogButton(const char* label, UI::ButtonVariant variant = UI::ButtonVariant::Default) {
			const float width = std::max(110.0f * Unit(), ImGui::CalcTextSize(label).x + 28.0f * Unit());
			return UI::Button(label, variant, UI::ButtonSize::Medium, UI::Size(width, UI::SpacingValues::ButtonHeight * Unit()));
		}

		// Puts the cursor so that two dialog buttons with these labels end at the right
		void AlignRight(const char* first, const char* second) {
			auto width = [](const char* label) { return std::max(110.0f * Unit(), ImGui::CalcTextSize(label).x + 28.0f * Unit()); };
			const float row = width(first) + width(second) + ImGui::GetStyle().ItemSpacing.x;
			ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - row));
		}

		bool EnterPressed() {
			return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
		}
	}

	// ------------------------------------------------------------------------
	// Opening and closing
	// ------------------------------------------------------------------------

	bool SceneDialog::Start(Mode mode, const fs::path& current) {
		const auto project = Project::GetActive();
		if (!project || project->GetAssetDirectory().empty()) return false;
		m_Mode = mode;
		m_Project = project->GetProjectDirectory();
		m_Assets = project->GetAssetDirectory();
		m_Current = current;
		m_Selected.clear();
		m_Accepted.clear();
		m_Cancel = false;
		m_Search[0] = 0;
		m_NamingFolder = false;
		m_Listing.Invalidate();
		return true;
	}

	void SceneDialog::OpenToSave(const fs::path& current, Chosen chosen, std::function<void()> cancelled) {
		if (IsOpen()) {
			if (cancelled) cancelled();
			return;
		}
		if (!Start(Mode::Save, current)) {
			const fs::path path = WithExtension(FileDialogs::SaveFile(SceneSession::kFileFilter));
			if (!path.empty()) chosen(path);
			else if (cancelled) cancelled();
			return;
		}
		m_Chosen = std::move(chosen);
		m_Cancelled = std::move(cancelled);

		// The folder of the scene when it is one of the assets (written as the tree writes it)
		std::error_code error;
		const fs::path relative = current.empty() ? fs::path() : fs::relative(current.parent_path(), m_Assets, error);
		if (!error && !relative.empty() && *relative.begin() != "..") m_Folder = relative == "." ? m_Assets : m_Assets / relative;
		else m_Folder = fs::is_directory(m_Assets / "Scenes", error) ? m_Assets / "Scenes" : m_Assets;

		const std::string name = current.empty()
			? AssetFiles::UniquePath(m_Folder, "New Scene", kExtension, AssetFiles::NumberStyle::Parenthesized).stem().string()
			: current.stem().string();
		strncpy_s(m_Name, sizeof(m_Name), name.c_str(), _TRUNCATE);
		Scan();
	}

	void SceneDialog::OpenToOpen(const fs::path& current, Chosen chosen) {
		if (IsOpen()) return;
		if (!Start(Mode::Open, current)) {
			const std::string path = FileDialogs::OpenFile(SceneSession::kFileFilter);
			if (!path.empty()) chosen(path);
			return;
		}
		m_Chosen = std::move(chosen);
		m_Cancelled = nullptr;
		Scan();
	}

	void SceneDialog::Finish(const fs::path& path) {
		// Taken out first: what they do may open the dialog again
		const Chosen chosen = std::move(m_Chosen);
		const std::function<void()> cancelled = std::move(m_Cancelled);
		m_Chosen = nullptr;
		m_Cancelled = nullptr;
		m_Mode = Mode::Closed;
		m_Files.clear();
		if (!path.empty()) { if (chosen) chosen(path); }
		else if (cancelled) cancelled();
	}

	void SceneDialog::Scan() {
		m_Files.clear();
		m_ScannedFolder = m_Folder;
		m_ScanTime = ImGui::GetTime();
		const auto project = Project::GetActive();
		const fs::path start = project && !project->GetConfig().StartScene.empty()
			? project->GetAssetFileSystemPath(project->GetConfig().StartScene) : fs::path();

		auto add = [&](const fs::directory_entry& entry) {
			std::error_code error;
			if (entry.path().extension() != kExtension || !entry.is_regular_file(error)) return;
			SceneFile file;
			file.Path = entry.path();
			file.Name = file.Path.stem().string();
			const fs::path relative = file.Path.parent_path().lexically_relative(m_Assets);
			file.Folder = relative.empty() || relative == "." ? "Assets" : "Assets/" + relative.generic_string();
			file.Time = entry.last_write_time(error);
			file.Size = entry.file_size(error);
			file.IsCurrent = !m_Current.empty() && fs::equivalent(file.Path, m_Current, error);
			file.IsStart = !start.empty() && fs::equivalent(file.Path, start, error);
			m_Files.push_back(std::move(file));
		};

		std::error_code error;
		if (m_Mode == Mode::Save) {
			for (auto it = fs::directory_iterator(m_Folder, error); !error && it != fs::directory_iterator(); it.increment(error)) add(*it);
			std::sort(m_Files.begin(), m_Files.end(), [](const SceneFile& a, const SceneFile& b) { return a.Name < b.Name; });
			return;
		}
		for (auto it = fs::recursive_directory_iterator(m_Assets, fs::directory_options::skip_permission_denied, error);
			!error && it != fs::recursive_directory_iterator(); it.increment(error)) {
			if (it->is_directory(error) && it->path().filename() == "Cache") it.disable_recursion_pending();
			else add(*it);
		}
		std::sort(m_Files.begin(), m_Files.end(), [](const SceneFile& a, const SceneFile& b) { return a.Time > b.Time; });
	}

	// ------------------------------------------------------------------------
	// Drawing
	// ------------------------------------------------------------------------

	void SceneDialog::OnImGuiRender() {
		if (!IsOpen()) return;
		const char* title = m_Mode == Mode::Save ? "Save Scene As" : "Open Scene";

		if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
		const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
		const float unit = Unit();
		ImGui::SetNextWindowSize(ImVec2(std::min(860.0f * unit, screen.x * 0.92f), std::min(560.0f * unit, screen.y * 0.9f)), ImGuiCond_Appearing);
		ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(560.0f * unit, screen.x), std::min(360.0f * unit, screen.y)), screen);
		UI::CenterNextWindow();
		bool open = true;
		if (ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
			ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavInputs)) {
			if (m_Mode == Mode::Save) DrawSave();
			else DrawOpen();
			if (m_Cancel || !m_Accepted.empty()) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		if (!open) m_Cancel = true;
		if (m_Cancel || !m_Accepted.empty()) {
			const fs::path accepted = std::move(m_Accepted);
			m_Accepted.clear();
			m_Cancel = false;
			Finish(accepted);
		}
	}

	void SceneDialog::DrawFolders(float height) {
		const ImGuiStyle& style = ImGui::GetStyle();
		float footer = ImGui::GetFrameHeight() + style.ItemSpacing.y;
		if (m_NamingFolder && !m_FolderError.empty()) footer += ImGui::GetTextLineHeightWithSpacing() * 2.0f;

		ImGui::BeginGroup();
		const float width = 230.0f * Unit();
		ImGui::BeginChild("##SceneFolders", ImVec2(width, height - footer), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNavInputs);
		UI::DirectoryTreeCallbacks callbacks;
		callbacks.onDirectorySelected = [this](const fs::path& path) { m_Folder = path; };
		callbacks.listFolders = [this, now = ImGui::GetTime()](const fs::path& folder, const std::function<void(const fs::path&, bool)>& add) {
			for (const FolderEntry& entry : m_Listing.Folders(folder, now))
				if (entry.Path.filename() != "Cache") add(entry.Path, entry.HasFolders);
		};
		m_Tree.Render(m_Assets, "Assets", m_Folder, callbacks);
		ImGui::EndChild();

		if (!m_NamingFolder) {
			if (UI::Button("New folder", UI::ButtonVariant::Default, UI::ButtonSize::Medium, UI::Size(width, ImGui::GetFrameHeight()))) {
				m_NamingFolder = m_FocusFolder = true;
				m_FolderName[0] = 0;
				m_FolderError.clear();
			}
		}
		else {
			if (m_FocusFolder) ImGui::SetKeyboardFocusHere();
			m_FocusFolder = false;
			ImGui::SetNextItemWidth(width);
			if (ImGui::InputTextWithHint("##NewFolder", "Folder name, then Enter", m_FolderName, sizeof(m_FolderName), ImGuiInputTextFlags_EnterReturnsTrue)) {
				const char* wrong = NameError(m_FolderName);
				const fs::path made = wrong ? fs::path() : AssetFiles::CreateFolder(m_Folder, m_FolderName);
				if (!made.empty()) {
					m_Folder = made;
					m_Listing.Invalidate();
					m_NamingFolder = false;
				}
				else {   // the field stays, to correct the name
					m_FolderError = wrong ? wrong : "It could not be created (does it exist already?)";
					m_FocusFolder = true;
				}
			}
			else if (ImGui::IsItemDeactivated()) m_NamingFolder = false;   // Escape or a click elsewhere
			if (m_NamingFolder && !m_FolderError.empty()) {
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
				UI::TextWrapped(m_FolderError, UI::TextVariant::Warning);
				ImGui::PopTextWrapPos();
			}
		}
		ImGui::EndGroup();
	}

	bool SceneDialog::DrawRow(const SceneFile& file, bool selected, bool twoLines) const {
		const float unit = Unit(), line = ImGui::GetTextLineHeight();
		const float height = (twoLines ? line * 2.0f : line) + 8.0f * unit;
		// The name is the item's label; it is drawn here, after the icon
		const std::string label = file.Name + "##" + file.Path.string();
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		const bool pressed = ImGui::Selectable(label.c_str(), selected,
			ImGuiSelectableFlags_NoAutoClosePopups | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, height));
		ImGui::PopStyleColor();
		if (!ImGui::IsItemVisible()) return pressed;

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
		const ImU32 text = UI::Colors::TextPrimary().ToImU32(), muted = UI::Colors::TextMuted().ToImU32();
		const float top = min.y + (max.y - min.y - (twoLines ? line * 2.0f : line)) * 0.5f;
		const float side = twoLines ? line * 1.5f : line;
		const AssetFileTypes::AssetType& type = AssetFileTypes::TypeOf(file.Path);
		UI::DrawIcon(dl, type.Icon, ImVec2(min.x + 6.0f * unit, min.y + (max.y - min.y - side) * 0.5f), side, type.Color.ToImU32());

		const std::string modified = "modified " + UI::TimeAgo(file.Time);
		const std::string size = DirectoryListing::FormatSize(file.Size);
		const float right = max.x - 8.0f * unit;
		const float sizeWidth = ImGui::CalcTextSize(size.c_str()).x, ageWidth = ImGui::CalcTextSize(modified.c_str()).x;
		float column;
		if (twoLines) {
			column = std::max(sizeWidth, ageWidth);
			dl->AddText(ImVec2(right - ageWidth, top), muted, modified.c_str());
			dl->AddText(ImVec2(right - sizeWidth, top + line), muted, size.c_str());
		}
		else {
			column = ageWidth + 70.0f * unit;
			dl->AddText(ImVec2(right - sizeWidth, top), muted, size.c_str());
			dl->AddText(ImVec2(right - column, top), muted, modified.c_str());
		}

		float tags = 0.0f;
		if (file.IsCurrent && twoLines) tags += ImGui::CalcTextSize("Open now").x + 16.0f * unit;
		if (file.IsStart && twoLines) tags += ImGui::CalcTextSize("Start scene").x + 16.0f * unit;

		float x = min.x + side + 14.0f * unit;
		const float room = right - column - 12.0f * unit - x;
		const std::string name = UI::FitText(file.Name, std::max(0.0f, room - tags));
		dl->AddText(ImVec2(x, top), text, name.c_str());
		if (!twoLines) return pressed;

		dl->AddText(ImVec2(x, top + line), muted, UI::FitText(file.Folder, std::max(0.0f, room)).c_str());
		x += ImGui::CalcTextSize(name.c_str()).x + 8.0f * unit;
		auto tag = [&](const char* what, UI::Color color) {
			const float width = ImGui::CalcTextSize(what).x + 10.0f * unit;
			dl->AddRectFilled(ImVec2(x, top), ImVec2(x + width, top + line), color.WithAlpha(0.2f).ToImU32(), 4.0f);
			dl->AddText(ImVec2(x + 5.0f * unit, top), color.ToImU32(), what);
			x += width + 6.0f * unit;
		};
		if (file.IsCurrent) tag("Open now", UI::Colors::Primary());
		if (file.IsStart) tag("Start scene", UI::Colors::Success());
		return pressed;
	}

	void SceneDialog::DrawSave() {
		const ImGuiStyle& style = ImGui::GetStyle();
		const bool wasNaming = m_NamingFolder;   // its Escape only leaves that field
		const float footer = ImGui::GetFrameHeight() + UI::SpacingValues::ButtonHeight * Unit()
			+ ImGui::GetTextLineHeight() * 2.0f + style.ItemSpacing.y * 5.0f;
		const float height = std::max(ImGui::GetContentRegionAvail().y - footer, 100.0f * Unit());

		DrawFolders(height);
		ImGui::SameLine();
		if (m_Folder != m_ScannedFolder || ImGui::GetTime() - m_ScanTime > 1.0) Scan();
		ImGui::BeginChild("##ScenesThere", ImVec2(0.0f, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNavInputs);
		if (m_Files.empty()) UI::TextStyled("No scenes in this folder", UI::TextVariant::Muted);
		for (const SceneFile& file : m_Files)
			if (DrawRow(file, file.Name == Stem(m_Name), false)) strncpy_s(m_Name, sizeof(m_Name), file.Name.c_str(), _TRUNCATE);
		ImGui::EndChild();

		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Name");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1.0f);
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		bool accept = ImGui::InputText("##SceneName", m_Name, sizeof(m_Name), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);

		const std::string name = Stem(m_Name);
		const char* wrong = NameError(name);
		const fs::path path = m_Folder / (name + kExtension);
		std::error_code error;
		const bool exists = !wrong && fs::exists(path, error);
		const fs::path relative = path.lexically_relative(m_Project);
		UI::TextStyled(wrong ? std::string() : (relative.empty() ? path : relative).generic_string(), UI::TextVariant::Muted);
		if (wrong) UI::TextStyled(wrong, UI::TextVariant::Warning);
		else if (exists) UI::TextStyled("There is a scene with this name: it will be replaced", UI::TextVariant::Warning);
		else ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));

		fs::path other;
		if (DialogButton("Other location...")) {
			other = WithExtension(FileDialogs::SaveFile(SceneSession::kFileFilter));
			if (!other.empty()) m_Accepted = other;
		}
		ImGui::SameLine();
		const char* save = exists ? "Replace" : "Save";
		AlignRight(save, "Cancel");
		ImGui::BeginDisabled(wrong != nullptr);
		accept |= DialogButton(save, UI::ButtonVariant::Primary);
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (DialogButton("Cancel")) m_Cancel = true;

		// Enter also after clicking a row, when no field has the keyboard
		if (!ImGui::IsWindowAppearing() && !wasNaming) {
			if (!ImGui::IsAnyItemActive() && EnterPressed()) accept = true;
			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_Cancel = true;
		}
		if (accept && !wrong && !m_Cancel && other.empty()) m_Accepted = path;
	}

	void SceneDialog::DrawOpen() {
		const ImGuiStyle& style = ImGui::GetStyle();
		const float unit = Unit();
		const float refresh = ImGui::GetFrameHeight();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - refresh - style.ItemSpacing.x);
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::InputTextWithHint("##SceneSearch", "Search scenes...", m_Search, sizeof(m_Search));
		ImGui::SameLine();
		UI::IconButtonProps props;
		props.Size = refresh;
		props.Tooltip = "Look for scenes again";
		if (UI::IconButton("Refresh", UI::Icon::Refresh, props)) Scan();

		std::vector<const SceneFile*> shown;
		int selected = -1;
		for (const SceneFile& file : m_Files) {
			if (m_Search[0] && !ImStristr(file.Name.c_str(), nullptr, m_Search, nullptr) && !ImStristr(file.Folder.c_str(), nullptr, m_Search, nullptr)) continue;
			if (file.Path == m_Selected) selected = static_cast<int>(shown.size());
			shown.push_back(&file);
		}

		bool moved = false;
		const int count = static_cast<int>(shown.size());
		if (count > 0) {
			if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) { selected = std::min(selected + 1, count - 1); moved = true; }
			else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) { selected = std::max(selected - 1, 0); moved = true; }
			// Enter opens the first one found
			if (selected < 0) { selected = 0; moved = true; }
			if (moved) m_Selected = shown[selected]->Path;
		}

		bool accept = false;
		const float footer = UI::SpacingValues::ButtonHeight * unit + style.ItemSpacing.y * 2.0f;
		ImGui::BeginChild("##AllScenes", ImVec2(0.0f, std::max(ImGui::GetContentRegionAvail().y - footer, 100.0f * unit)),
			ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNavInputs);
		if (shown.empty()) UI::TextStyled(m_Search[0] ? "Nothing matches the search" : "The project has no scenes", UI::TextVariant::Muted);
		for (int i = 0; i < count; i++) {
			if (DrawRow(*shown[i], i == selected, true)) {
				m_Selected = shown[i]->Path;
				selected = i;
				accept = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
			}
			if (moved && i == selected) ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
		}
		ImGui::EndChild();

		fs::path browsed;
		if (DialogButton("Browse...")) {
			browsed = FileDialogs::OpenFile(SceneSession::kFileFilter);
			if (!browsed.empty()) m_Accepted = browsed;
		}
		ImGui::SameLine();
		AlignRight("Open", "Cancel");
		ImGui::BeginDisabled(selected < 0);
		accept |= DialogButton("Open", UI::ButtonVariant::Primary);
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (DialogButton("Cancel")) m_Cancel = true;

		if (!ImGui::IsWindowAppearing()) {
			if (EnterPressed()) accept = true;
			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_Cancel = true;
		}
		if (accept && selected >= 0 && !m_Cancel && browsed.empty()) m_Accepted = shown[selected]->Path;
	}

}
