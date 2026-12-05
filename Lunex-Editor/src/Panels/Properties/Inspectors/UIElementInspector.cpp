#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Game UI element

namespace Lunex::Inspectors {

	void DrawUIElement(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<UIElementComponent>("UI Element", entity, [](auto& c) {
			using ET = UIElementComponent::ElementType;
			ComponentDrawer::BeginIndent();
			PropertyEnum("Type", c.Type, { "Panel", "Text", "Image", "Button", "Toggle", "Slider", "Progress Bar", "Input Field" });
			PropertyEnum("Anchor", c.Anchor, { "Top Left", "Top", "Top Right", "Left", "Center", "Right", "Bottom Left", "Bottom", "Bottom Right", "Stretch" });
			const bool stretch = c.Anchor == UIElementComponent::AnchorPreset::Stretch;
			PropertyDragVec2(stretch ? "Left / Top" : "Position", c.Position, 1.0f);
			PropertyDragVec2(stretch ? "Right / Bottom" : "Size", c.Size, 1.0f);
			PropertyDragInt("Order", c.Order, -1000, 1000);
			PropertyCheckbox("Visible", c.Visible);
			PropertyCheckbox("Interactable", c.Interactable);
			if (c.Type != ET::Image && c.Type != ET::Slider) {
				Separator();
				PropertyText("Text", c.Text, true);
				PropertyFloat("Font Size", c.FontSize, 0.5f, 4.0f, 400.0f);
				int align = c.TextAlign;
				if (PropertyDropdown("Align", align, std::vector<std::string>{ "Left", "Center", "Right" })) c.TextAlign = align;
				PropertyColorAlpha("Text Color", c.TextColor);
			}
			Separator();
			if (c.Type != ET::Text) PropertyColorAlpha("Color", c.Color);
			if (c.Type == ET::Button || c.Type == ET::InputField || c.Type == ET::Toggle) PropertyColorAlpha("Hover", c.HoverColor);
			if (c.Type == ET::Button) PropertyColorAlpha("Pressed", c.PressedColor);
			if (c.Type == ET::Slider || c.Type == ET::ProgressBar || c.Type == ET::Toggle) PropertyColorAlpha("Accent", c.AccentColor);
			if (c.Type != ET::Text) {
				PropertyFloat("Rounding", c.Rounding, 0.5f, 0.0f, 500.0f);
				PropertyFloat("Border", c.BorderSize, 0.1f, 0.0f, 50.0f);
				if (c.BorderSize > 0.0f) PropertyColorAlpha("Border Color", c.BorderColor);
			}
			if (c.Type == ET::Panel || c.Type == ET::Image || c.Type == ET::Button) {
				PropertyText("Image", c.ImagePath);
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
						const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
						std::filesystem::path p(data->FilePath);
						if (Project::GetActive()) {
							std::error_code ec;
							auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
							if (!ec && !rel.empty()) p = rel;
						}
						c.ImagePath = p.generic_string();
					}
					ImGui::EndDragDropTarget();
				}
			}
			if (c.Type == ET::Slider || c.Type == ET::ProgressBar) {
				Separator();
				PropertyFloat("Min", c.MinValue, 0.05f, -1e6f, 1e6f);
				PropertyFloat("Max", c.MaxValue, 0.05f, -1e6f, 1e6f);
				PropertyFloat("Value", c.Value, 0.01f, c.MinValue, c.MaxValue);
			}
			if (c.Type == ET::Toggle) PropertyCheckbox("Checked", c.Checked);
			if (c.Type == ET::Button || c.Type == ET::Toggle) {
				Separator();
				using CA = UIElementComponent::ClickAction;
				PropertyEnum("On Click", c.Action, { "None (scripts)", "Load Scene", "Pause", "Resume", "Quit Game", "Save Game", "Load Game", "Show Element", "Hide Element", "Toggle Element" });
				if (c.Action == CA::LoadScene) PropertyText("Scene", c.ActionTarget);
				else if (c.Action == CA::SaveGame || c.Action == CA::LoadGame) PropertyText("Slot", c.ActionTarget);
				else if (c.Action == CA::ShowElement || c.Action == CA::HideElement || c.Action == CA::ToggleElement) PropertyText("Element", c.ActionTarget);
			}
			ComponentDrawer::EndIndent();
		});
	}

}
