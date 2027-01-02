#include "stpch.h"
#include "EditorLayouts.h"

#include "Core/Platform.h"
#include "Log/Log.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Lunex::EditorLayouts {

	namespace {
		namespace fs = std::filesystem;

		enum class Area : uint8_t { Center, Outliner, Details, Bottom, Log, Side, SideTop, Strip, Count };

		struct WindowPlace {
			const char* Name;      // as imgui.ini knows it: "###id" for the titles that change
			Area Where;
			const char* Beside;    // the window it opens next to, when no layout has placed it
		};

		constexpr WindowPlace kWindows[] = {
			{ "Viewport", Area::Center, nullptr },
			{ "Scene Hierarchy", Area::Outliner, nullptr },
			{ "Properties", Area::Details, nullptr },
			{ "Content Browser", Area::Bottom, nullptr },
			{ "Console", Area::Log, "Content Browser" },
			{ "Settings", Area::Side, nullptr },
			{ "Stats", Area::SideTop, "Settings" },
			{ "Timeline", Area::Strip, nullptr },
			// Of the scene, beside the settings
			{ "Scene Cost", Area::Side, "Settings" },
			{ "History", Area::Side, "Settings" },
			{ "Job System Monitor", Area::Side, "Settings" },
			{ "Multiplayer", Area::Side, "Settings" },
			{ "Outline Preferences", Area::Side, "Settings" },
			// Along time, or over the scene that is being looked at
			{ "Animation Editor", Area::Bottom, "Content Browser" },
			{ "###SequencerPanel", Area::Bottom, "Content Browser" },
			{ "Audio", Area::Bottom, "Content Browser" },
			{ "###WorldNodesPanel", Area::Bottom, "Content Browser" },
			// Documents: a tab beside the view
			{ "UI Editor", Area::Center, "Viewport" },
			{ "Plugins", Area::Center, "Viewport" },
			{ "Input Settings", Area::Center, "Viewport" },
			{ "###MaterialEditor", Area::Center, "Viewport" },
			{ "###MaterialGraphPanel", Area::Center, "Viewport" },
			{ "###BlueprintEditor", Area::Center, "Viewport" },
			{ "###AnimGraphPanel", Area::Center, "Viewport" },
			{ "###BehaviorTreePanel", Area::Center, "Viewport" },
			{ "###GeometryNodesPanel", Area::Center, "Viewport" },
			{ "###NaturePanel", Area::Center, "Viewport" },
			{ "###HairStudioPanel", Area::Center, "Viewport" },
			{ "###SimulationPanel", Area::Center, "Viewport" },
			{ "###SoundGraphPanel", Area::Center, "Viewport" },
			{ "###DataTablePanel", Area::Center, "Viewport" },
			{ "###AudioEditor", Area::Center, "Viewport" },
			{ "###MusicEditor", Area::Center, "Viewport" },
			{ "###ShaderEditor", Area::Center, "Viewport" },
		};

		const std::vector<Builtin> kBuiltins = {
			{ "Lunex", "The entities and their properties at the left, the settings at the right" },
			{ "Unreal", "Everything about the selection at the right, the files below" },
			{ "Wide View", "The scene as large as it gets, one narrow column beside it" },
			{ "Animation", "The timeline and the curves with half of the height" },
		};

		using Nodes = std::array<ImGuiID, size_t(Area::Count)>;

		std::string s_Wanted, s_Text;
		bool s_DockLoose = false, s_Started = false;

		std::string Utf8(const fs::path& path) { const auto text = path.u8string(); return std::string(text.begin(), text.end()); }
		fs::path Folder() { return Platform::RoamingDataDir() / "Lunex" / "Layouts"; }
		fs::path FileOf(const std::string& name) { return Folder() / fs::u8path(name + ".ini"); }

		bool IsBuiltin(const std::string& name) {
			return std::any_of(kBuiltins.begin(), kBuiltins.end(), [&](const Builtin& b) { return name == b.Name; });
		}

		ImGuiID Split(ImGuiID& from, ImGuiDir side, float part) {
			ImGuiID taken = 0;
			ImGui::DockBuilderSplitNode(from, side, part, &taken, &from);
			return taken;
		}

		// The part of the area that `pixels` of this screen are
		float Part(float pixels, float area, float least, float most) {
			return std::clamp(pixels * ImGui::GetFontSize() / 16.0f / std::max(area, 1.0f), least, most);
		}

		Nodes Arrange(const std::string& name, ImGuiID root, const ImVec2& size) {
			Nodes n{};
			auto at = [&n](Area a) -> ImGuiID& { return n[size_t(a)]; };
			ImGuiID center = root;
			const float column = Part(430.0f, size.x, 0.14f, 0.26f);

			if (name == "Unreal" || name == "Wide View") {
				const bool wide = name == "Wide View";
				ImGuiID right = Split(center, ImGuiDir_Right, wide ? Part(380.0f, size.x, 0.12f, 0.22f) : column);
				at(Area::Outliner) = Split(right, ImGuiDir_Up, 0.36f);
				at(Area::Details) = at(Area::Side) = at(Area::SideTop) = right;
				ImGuiID bottom = Split(center, ImGuiDir_Down, wide ? 0.22f : 0.32f);
				at(Area::Strip) = Split(bottom, ImGuiDir_Up, 0.24f);
				at(Area::Bottom) = at(Area::Log) = bottom;
			}
			else {
				const bool animation = name == "Animation";
				ImGuiID left = Split(center, ImGuiDir_Left, column);
				at(Area::Outliner) = Split(left, ImGuiDir_Up, 0.4f);
				at(Area::Details) = left;
				if (animation) at(Area::Side) = at(Area::SideTop) = left;
				else {
					ImGuiID right = Split(center, ImGuiDir_Right, column / (1.0f - column));
					at(Area::SideTop) = Split(right, ImGuiDir_Up, 0.38f);
					at(Area::Side) = right;
				}
				ImGuiID bottom = Split(center, ImGuiDir_Down, animation ? 0.48f : 0.34f);
				at(Area::Strip) = Split(bottom, ImGuiDir_Up, animation ? 0.16f : 0.24f);
				at(Area::Log) = animation ? bottom : Split(bottom, ImGuiDir_Right, 0.34f);
				at(Area::Bottom) = bottom;
			}
			at(Area::Center) = center;
			return n;
		}

		ImGuiID DockOf(const char* window) {
			if (const ImGuiWindow* w = ImGui::FindWindowByName(window)) return w->DockId;
			const ImGuiWindowSettings* s = ImGui::FindWindowSettingsByID(ImHashStr(window));
			return s ? s->DockId : 0;
		}

		// Only the windows: the columns of the tables and the rest of imgui.ini are not a layout
		std::string OnlyWindows(const std::string& ini) {
			std::istringstream in(ini);
			std::string out;
			bool keep = false;
			for (std::string line; std::getline(in, line);) {
				if (!line.empty() && line[0] == '[') keep = line.rfind("[Window]", 0) == 0 || line.rfind("[Docking]", 0) == 0;
				if (keep) out += line + "\n";
			}
			return out;
		}
	}

	const std::vector<Builtin>& GetBuiltins() { return kBuiltins; }

	void Place(const char* window) {
		const WindowPlace* place = std::find_if(std::begin(kWindows), std::end(kWindows), [&](const WindowPlace& w) { return std::strcmp(w.Name, window) == 0; });
		if (place == std::end(kWindows) || !place->Beside) return;
		if (const ImGuiID dock = DockOf(place->Beside); dock && ImGui::DockBuilderGetNode(dock)) ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
	}

	bool BringForward(const char* window) {
		ImGuiWindow* w = ImGui::FindWindowByName(window);
		if (!w || !w->WasActive || !w->DockIsActive || w->DockTabIsVisible) return false;
		ImGui::FocusWindow(w);
		return true;
	}

	void Use(const std::string& name) {
		if (IsBuiltin(name)) { s_Wanted = name; return; }
		std::ifstream file(FileOf(name), std::ios::binary);
		std::stringstream text;
		text << file.rdbuf();
		if (!file || text.str().empty()) { LNX_LOG_WARN("The layout {0} could not be read", name); return; }
		s_Text = text.str();
	}

	void DockLoose() { s_DockLoose = true; }

	std::vector<std::string> GetSaved() {
		std::vector<std::string> names;
		std::error_code ec;
		for (const auto& entry : fs::directory_iterator(Folder(), ec))
			if (entry.path().extension() == ".ini") names.push_back(Utf8(entry.path().stem()));
		std::sort(names.begin(), names.end());
		return names;
	}

	bool Save(const std::string& name, std::string& error) {
		if (name.find_first_not_of(' ') == std::string::npos) { error = "It needs a name"; return false; }
		if (name.find_first_of("\\/:*?\"<>|") != std::string::npos || name.back() == '.' || name.back() == ' ') { error = "That name cannot be a file"; return false; }
		if (IsBuiltin(name)) { error = "There is one of the editor with that name"; return false; }
		std::error_code ec;
		fs::create_directories(Folder(), ec);
		std::ofstream file(FileOf(name), std::ios::binary | std::ios::trunc);
		file << OnlyWindows(ImGui::SaveIniSettingsToMemory());
		file.close();
		if (!file) error = "It could not be written in " + Utf8(Folder());
		return bool(file);
	}

	void Remove(const std::string& name) {
		std::error_code ec;
		fs::remove(FileOf(name), ec);
	}

	void LoadPending() {
		if (s_Text.empty()) return;
		ImGui::LoadIniSettingsFromMemory(s_Text.c_str(), s_Text.size());
		ImGui::MarkIniSettingsDirty();
		s_Text.clear();
	}

	void BuildPending(ImGuiID dockSpace, const ImVec2& size) {
		// Without a saved arrangement (a new computer), the first one
		if (!s_Started) {
			s_Started = true;
			const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockSpace);
			if (s_Wanted.empty() && (!node || (!node->IsSplitNode() && node->Windows.empty() && !DockOf("Viewport")))) s_Wanted = kBuiltins[0].Name;
		}

		if (!s_Wanted.empty()) {
			ImGui::DockBuilderRemoveNode(dockSpace);
			ImGui::DockBuilderAddNode(dockSpace, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(dockSpace, size);
			const Nodes nodes = Arrange(s_Wanted, dockSpace, size);
			for (const WindowPlace& w : kWindows) ImGui::DockBuilderDockWindow(w.Name, nodes[size_t(w.Where)]);
			ImGui::DockBuilderFinish(dockSpace);
			s_Wanted.clear();
			s_DockLoose = false;
		}
		else if (s_DockLoose) {
			s_DockLoose = false;
			for (const WindowPlace& w : kWindows) {
				if (!w.Beside || DockOf(w.Name)) continue;
				if (const ImGuiID dock = DockOf(w.Beside); dock && ImGui::DockBuilderGetNode(dock)) ImGui::DockBuilderDockWindow(w.Name, dock);
			}
		}
		else return;
		ImGui::MarkIniSettingsDirty();
	}

}
