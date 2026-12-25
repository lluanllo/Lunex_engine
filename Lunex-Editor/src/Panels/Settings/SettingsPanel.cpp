#include "stpch.h"
#include "SettingsPanel.h"

#include "Pages/PathTracerPage.h"
#include "Pages/PhysicsPage.h"
#include "Pages/ProjectPage.h"
#include "Pages/RasterPage.h"
#include "Pages/RenderPage.h"
#include "Pages/ViewportPage.h"
#include "Pages/WorldPage.h"
#include "UI/LunexUI.h"
#include "ImGui/ImGuiLayer.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kColumnWidth = 36.0f;
		constexpr float kTabSize = 28.0f;
	}

	SettingsPanel::SettingsPanel() {
		m_Pages.push_back(std::make_unique<RenderPage>());
		m_Pages.push_back(std::make_unique<PathTracerPage>());
		m_Pages.push_back(std::make_unique<RasterPage>());
		m_Pages.push_back(std::make_unique<WorldPage>());
		m_Pages.push_back(std::make_unique<PhysicsPage>());
		m_Pages.push_back(std::make_unique<ViewportPage>());
		m_Pages.push_back(std::make_unique<ProjectPage>());
	}

	SettingsPanel::~SettingsPanel() = default;

	void SettingsPanel::OnImGuiRender() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		const bool visible = UI::BeginPanel("Settings");
		ImGui::PopStyleVar();
		if (visible) {
			DrawPageColumn();
			ImGui::SameLine(0, 0);
			DrawPage();
		}
		UI::EndPanel();
	}

	void SettingsPanel::DrawPageColumn() {
		using namespace UI;
		ImGui::PushStyleColor(ImGuiCol_ChildBg, Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##SettingsPages", ImVec2(kColumnWidth, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGui::Dummy(ImVec2(0, 4));
		for (size_t i = 0; i < m_Pages.size(); i++) {
			const SettingsPage& page = *m_Pages[i];
			ImGui::SetCursorPosX((kColumnWidth - kTabSize) * 0.5f);
			const ImVec2 p = ImGui::GetCursorScreenPos();
			ImGui::PushID(static_cast<int>(i));
			if (ImGui::InvisibleButton("##page", ImVec2(kTabSize, kTabSize))) m_Active = i;
			const bool hovered = ImGui::IsItemHovered();
			ImGui::PopID();
			if (hovered) ImGui::SetTooltip("%s", page.GetTooltip());
			const bool active = m_Active == i;
			if (active || hovered)
				dl->AddRectFilled(p, ImVec2(p.x + kTabSize, p.y + kTabSize),
					(active ? Colors::Primary().WithAlpha(0.85f) : Colors::BgHover()).ToImU32(), 5.0f);
			const float inset = 6.0f;
			UI::DrawIcon(dl, page.GetIcon(), ImVec2(p.x + inset, p.y + inset), kTabSize - inset * 2.0f,
				(active ? Color(1, 1, 1, 1) : Colors::TextSecondary()).ToImU32());
			ImGui::Dummy(ImVec2(0, 2));
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
	}

	void SettingsPanel::DrawPage() {
		using namespace UI;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
		ImGui::BeginChild("##SettingsPage", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
		if (m_Active < m_Pages.size()) {
			SettingsPage& page = *m_Pages[m_Active];
			ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
			ImGui::TextColored(Colors::TextSecondary().ToImVec4(), "%s", page.GetName());
			ImGui::PopFont();
			ImGui::Dummy(ImVec2(0, 2));
			SetPropertySplitLayout(true);
			ImGui::PushID(page.GetName());
			page.Draw(m_Context);
			ImGui::PopID();
			SetPropertySplitLayout(false);
		}
		ImGui::EndChild();
		ImGui::PopStyleVar();
	}

}
