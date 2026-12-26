/**
 * @file PropertiesPanel.cpp
 * @brief Properties panel: the entity header and the cards of its components
 */

#include "stpch.h"
#include "PropertiesPanel.h"
#include "ComponentInspectorRegistry.h"
#include "UI/Controls/PickerMenu.h"

#include "UI/LunexUI.h"
#include "ImGui/ImGuiLayer.h"
#include "Scene/Components.h"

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
		const float width = ImGui::GetContentRegionAvail().x, size = 44.0f;
		const auto centered = [&](const char* text) {
			ImGui::SetCursorPosX(std::max((width - ImGui::CalcTextSize(text).x) * 0.5f, 0.0f) + ImGui::GetStyle().WindowPadding.x);
			ImGui::TextDisabled("%s", text);
		};
		ImGui::SetCursorPosY(ImGui::GetWindowHeight() * 0.34f);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		UI::DrawIcon(ImGui::GetWindowDrawList(), UI::Icon::BoxSelect, ImVec2(at.x + (width - size) * 0.5f, at.y), size, ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.5f));
		ImGui::Dummy(ImVec2(width, size + 8.0f));
		centered("Nothing selected");
		centered("Click something in the scene");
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
			OpenPopup("AddComponent");
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a component");
	}

	void PropertiesPanel::DrawAddMenu(Entity entity) {
		using UI::ComponentCategory, UI::ComponentDrawer, UI::Icon;
		if (!UI::PickerMenu::Begin("AddComponent")) return;
		constexpr std::pair<ComponentCategory, Icon> categories[] = {
			{ ComponentCategory::Rendering, Icon::Render }, { ComponentCategory::Physics, Icon::Physics }, { ComponentCategory::Logic, Icon::AssetBlueprint },
			{ ComponentCategory::Animation, Icon::AssetAnimation }, { ComponentCategory::Audio, Icon::AssetAudio }, { ComponentCategory::Interface, Icon::BoxSelect },
		};
		std::vector<UI::PickerItem> items;
		for (const auto& [category, symbol] : categories) {
			const ImU32 color = ImGui::ColorConvertFloat4ToU32(ComponentDrawer::CategoryColor(category));
			for (const ComponentInspector& inspector : GetComponentInspectors()) {
				if (inspector.Category != category || !inspector.Add || inspector.Has(entity)) continue;
				UI::PickerItem item{ ComponentDrawer::CategoryName(category), inspector.Name, inspector.Help, symbol, color };
				item.DrawSymbol = [&inspector](ImDrawList* dl, ImVec2 at, float size, ImU32 tint) { ComponentDrawer::DrawIcon(dl, inspector.Name, at, size, tint); };
				item.Pick = [&inspector, entity] { inspector.Add(entity); };
				items.push_back(std::move(item));
			}
		}
		UI::PickerMenu::Draw("AddComponent", "What do you want to add?", items);
		UI::PickerMenu::End();
	}

}
