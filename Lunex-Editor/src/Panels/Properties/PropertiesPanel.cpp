/**
 * @file PropertiesPanel.cpp
 * @brief Properties panel: the entity header and the cards of its components
 */

#include "stpch.h"
#include "PropertiesPanel.h"
#include "ComponentInspectorRegistry.h"

#include "UI/LunexUI.h"
#include "ImGui/ImGuiLayer.h"
#include "Scene/Components.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace Lunex {

	PropertiesPanel::PropertiesPanel(const Ref<Scene>& context) {
		SetContext(context);
	}

	void PropertiesPanel::SetContext(const Ref<Scene>& context) {
		m_Context = context;
		m_SelectedEntity = {};
		m_Inspector.ActiveScene = context.get();
	}

	void PropertiesPanel::SetSelectedEntity(Entity entity) {
		m_SelectedEntity = entity;
	}

	void PropertiesPanel::OnImGuiRender() {
		using namespace UI;
		if (!BeginPanel("Properties")) {
			EndPanel();
			return;
		}
		if (m_SelectedEntity && m_SelectedEntity.GetScene() == m_Context.get()) {
			DrawComponents(m_SelectedEntity);
		}
		else {
			if (m_SelectedEntity && m_SelectedEntity.GetScene() != m_Context.get()) m_SelectedEntity = {};
			DrawEmptyState();
		}
		EndPanel();
	}

	void PropertiesPanel::DrawEmptyState() {
		const float windowWidth = ImGui::GetContentRegionAvail().x;
		const float windowHeight = ImGui::GetWindowHeight();
		ImGui::SetCursorPosX((windowWidth - ImGui::CalcTextSize("No entity selected").x) * 0.5f);
		ImGui::SetCursorPosY(windowHeight * 0.4f);
		UI::TextStyled("No entity selected", UI::TextVariant::Muted);
	}

	void PropertiesPanel::DrawComponents(Entity entity) {
		using namespace UI;
		DrawHeader(entity);
		DrawAddMenu(entity);
		if (m_Context->GetMode() == SceneMode::Edit && m_PrefabCard.Draw(entity)) return;

		// Category chips of the components in use
		const auto& inspectors = GetComponentInspectors();
		std::vector<ComponentCategory> present;
		for (const auto& inspector : inspectors)
			if (inspector.Has(entity) && std::find(present.begin(), present.end(), inspector.Category) == present.end())
				present.push_back(inspector.Category);
		ComponentDrawer::DrawFilterBar(present);
		AddSpacing(SpacingValues::XS);

		for (const auto& inspector : inspectors) inspector.Draw(entity, m_Inspector);
	}

	void PropertiesPanel::DrawHeader(Entity entity) {
		// Name + Add button
		using namespace UI;
		const float h = ImGui::GetFrameHeight() + 6.0f;
		ScopedStyle padding(ImGuiStyleVar_FramePadding, ImVec2(10.0f, ImGui::GetStyle().FramePadding.y + 3.0f));
		const float addWidth = ImGui::CalcTextSize("+  Add").x + 26.0f;
		if (entity.HasComponent<TagComponent>()) {
			auto& tag = entity.GetComponent<TagComponent>().Tag;
			char buffer[256];
			memset(buffer, 0, sizeof(buffer));
			strcpy_s(buffer, sizeof(buffer), tag.c_str());
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - addWidth - 6.0f);
			ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
			if (ImGui::InputText("##Tag", buffer, sizeof(buffer))) tag = std::string(buffer);
			ImGui::PopFont();
			ImGui::SameLine(0.0f, 6.0f);
		}
		if (Button("+  Add", ButtonVariant::Primary, ButtonSize::Medium, Size(addWidth, h))) {
			m_AddSearch[0] = 0;
			OpenPopup("AddComponent");
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a component");
	}

	void PropertiesPanel::DrawAddMenu(Entity entity) {
		ImGui::SetNextWindowSize(ImVec2(290.0f, 440.0f));
		if (!ImGui::BeginPopup("AddComponent")) return;
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##addsearch", "Search", m_AddSearch, sizeof(m_AddSearch));
		ImGui::Spacing();
		if (ImGui::BeginChild("##addlist")) {
			m_AddCategory = UI::ComponentCategory::All;
			for (const auto& inspector : GetComponentInspectors())
				if (inspector.Add && !inspector.Has(entity)) DrawAddEntry(entity, inspector);
		}
		ImGui::EndChild();
		ImGui::EndPopup();
	}

	void PropertiesPanel::DrawAddEntry(Entity entity, const ComponentInspector& inspector) {
		using UI::ComponentDrawer;
		const std::string& name = inspector.Name;
		const UI::ComponentCategory category = inspector.Category;
		auto lower = [](std::string t) { for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return t; };
		if (m_AddSearch[0] && lower(name).find(lower(m_AddSearch)) == std::string::npos &&
			lower(ComponentDrawer::CategoryName(category)).find(lower(m_AddSearch)) == std::string::npos) return;
		const ImVec4 tint = ComponentDrawer::CategoryColor(category);
		if (category != m_AddCategory) {
			m_AddCategory = category;
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
			ImGui::TextColored(tint, "%s", ComponentDrawer::CategoryName(category));
		}
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float h = ImGui::GetTextLineHeight() + 8.0f;
		const bool picked = ImGui::Selectable(("##" + name).c_str(), false, 0, ImVec2(0.0f, h));
		ComponentDrawer::DrawIcon(ImGui::GetWindowDrawList(), name, ImVec2(p.x + 6.0f, p.y + (h - 16.0f) * 0.5f), 16.0f, ImGui::ColorConvertFloat4ToU32(tint));
		ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 32.0f, p.y + 4.0f), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
		if (picked) {
			inspector.Add(entity);
			ImGui::CloseCurrentPopup();
		}
	}

}
