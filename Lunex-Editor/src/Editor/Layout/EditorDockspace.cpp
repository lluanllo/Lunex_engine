#include "stpch.h"
#include "EditorDockspace.h"

#include "UI/Lunexi/Theme.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		// Names the saved layout (imgui.ini) is keyed by
		constexpr const char* kHostWindow = "DockSpace Demo";
		constexpr const char* kDockSpace = "MyDockSpace";
		constexpr float kMinPanelWidth = 370.0f;   // docked panels never get narrower
		const ImVec2 kMenuBarPadding{ 8.0f, 22.0f };   // taller menu bar
	}

	void EditorDockspace::Begin() {
		// The user's saved preset overrides the engine's base style once
		if (!m_ThemeLoaded) { UI::Theme::LoadUserPreference(); m_ThemeLoaded = true; }

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->Pos);
		ImGui::SetNextWindowSize(viewport->Size);
		ImGui::SetNextWindowViewport(viewport->ID);

		const ImGuiWindowFlags flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
			ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, kMenuBarPadding);
		ImGui::Begin(kHostWindow, nullptr, flags);
		ImGui::PopStyleVar(4);

		if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) {
			ImGuiStyle& style = ImGui::GetStyle();
			const float minWidth = style.WindowMinSize.x;
			style.WindowMinSize.x = kMinPanelWidth;
			EditorLayouts::BuildPending(ImGui::GetID(kDockSpace), ImGui::GetContentRegionAvail());
			ImGui::DockSpace(ImGui::GetID(kDockSpace), ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
			style.WindowMinSize.x = minWidth;
		}
	}

	void EditorDockspace::End() {
		ImGui::End();
	}

}
