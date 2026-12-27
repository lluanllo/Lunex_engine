#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/UIText.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "Editor/Entities/InterfaceElements.h"
#include "Interface/UILayout.h"
#include "Interface/UIText.h"
#include "Interface/UITween.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Viewport/InterfaceGizmo.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>

// Game interface: elements and canvases

namespace Lunex::Inspectors {

	namespace {
		using UE = UIElementComponent;
		using ET = UE::ElementType;

		template<typename Fn>
		void Section(const char* name, bool open, Fn draw) {
			if (!ImGui::CollapsingHeader(name, open ? ImGuiTreeNodeFlags_DefaultOpen : 0)) return;
			ImGui::PushID(name);
			draw();
			ImGui::PopID();
		}

		void PropertyVec4(const char* label, glm::vec4& v, const char* tooltip) {
			UI::BeginPropertyRow(label, tooltip);
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragFloat4((std::string("##") + label).c_str(), glm::value_ptr(v), 0.5f, 0.0f, 10000.0f, "%.0f");
			UI::EndPropertyRow();
		}

		// The nine points of a rect as a 3 x 3 pad, and Stretch. Returns the one clicked
		int AnchorPad(const char* label, int value, bool stretch, const char* tooltip) {
			int clicked = -1;
			UI::BeginPropertyRow(label, tooltip);
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const float cell = 18.0f;
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			ImGui::PushID(label);
			ImGui::InvisibleButton("##pad", ImVec2(cell * 3.0f, cell * 3.0f));
			const bool hovered = ImGui::IsItemHovered();
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			dl->AddRect(origin, ImVec2(origin.x + cell * 3.0f, origin.y + cell * 3.0f), IM_COL32(110, 115, 125, 255), 3.0f);
			for (int i = 0; i < 9; i++) {
				const ImVec2 c(origin.x + cell * (static_cast<float>(i % 3) + 0.5f), origin.y + cell * (static_cast<float>(i / 3) + 0.5f));
				const bool on = hovered && std::abs(mouse.x - c.x) < cell * 0.5f && std::abs(mouse.y - c.y) < cell * 0.5f;
				dl->AddCircleFilled(c, i == value || value == 9 ? 5.0f : 3.0f, i == value || value == 9 ? IM_COL32(255, 150, 30, 255) : on ? IM_COL32_WHITE : IM_COL32(130, 135, 145, 255));
				if (on && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = i;
			}
			if (stretch) {
				ImGui::SameLine();
				if (ImGui::Button("Stretch")) clicked = 9;
			}
			ImGui::PopID();
			UI::EndPropertyRow();
			return clicked;
		}

		void DrawPlace(Entity entity, UE& c) {
			using namespace UI;
			Scene* scene = entity.GetScene();
			const bool flow = scene && InterfaceGizmo::IsInContainer(*scene, entity);
			if (flow) UI::TextWrapped("Placed by the layout of its parent", UI::TextVariant::Muted);
			const int anchor = AnchorPad("Anchor", static_cast<int>(c.Anchor), true, "The point of the parent it keeps its distance to. Shift: also move there");
			if (anchor >= 0) InterfaceGizmo::SetAnchorPreset(entity, anchor, ImGui::GetIO().KeyShift);
			bool custom = c.Anchor == UE::AnchorPreset::Custom;
			if (PropertyCheckbox("Custom Anchors", custom, "Anchors at any point of the parent, different for each side")) {
				if (custom) {
					glm::vec2 min, max, pivot;
					UILayout::Preset(static_cast<int>(c.Anchor), min, max, pivot);
					InterfaceGizmo::SetAnchors(entity, min, max, pivot);
				}
				else InterfaceGizmo::SetAnchorPreset(entity, static_cast<int>(UE::AnchorPreset::Center), false);
			}
			if (custom) {
				glm::vec2 min = c.AnchorMin, max = c.AnchorMax, pivot = c.Pivot;
				PropertyDragVec2("Anchor Min", min, 0.005f);
				PropertyDragVec2("Anchor Max", max, 0.005f);
				PropertyDragVec2("Pivot", pivot, 0.005f);
				if (min != c.AnchorMin || max != c.AnchorMax || pivot != c.Pivot) {
					min = glm::clamp(min, glm::vec2(0.0f), glm::vec2(1.0f));
					InterfaceGizmo::SetAnchors(entity, min, glm::clamp(max, min, glm::vec2(1.0f)), pivot);
				}
			}
			const bool stretch = c.Anchor == UE::AnchorPreset::Stretch || (custom && c.AnchorMax != c.AnchorMin);
			if (!flow) PropertyDragVec2(stretch ? "Left / Top" : "Position", c.Position, 1.0f);
			PropertyDragVec2(stretch && !flow ? "Right / Bottom" : "Size", c.Size, 1.0f);
			PropertyCheckbox("Fit Width", c.FitWidth, "As wide as its text, image or children");
			PropertyCheckbox("Fit Height", c.FitHeight, "As high as its text, image or children");
			if (flow || c.IgnoreLayout) {
				PropertyFloat("Grow", c.Grow, 0.05f, 0.0f, 100.0f, "Share of the free space of the container it takes");
				PropertyCheckbox("Ignore Layout", c.IgnoreLayout, "Placed by its anchors, not by the container");
			}
			PropertyDragInt("Order", c.Order, -1000, 1000);
			PropertyCheckbox("Visible", c.Visible);
			PropertyCheckbox("Interactable", c.Interactable, "Off: it and what is inside do not react");
		}

		void DrawChildren(UE& c) {
			using namespace UI;
			PropertyDropdown("Layout", c.Layout, std::vector<std::string>{ "None (anchors)", "Row", "Column", "Grid" });
			PropertyVec4("Padding", c.Padding, "Left, top, right, bottom");
			if (c.Layout) {
				PropertyDragVec2("Spacing", c.Spacing, 0.5f);
				if (c.Layout == 3) PropertyInt("Columns", c.Columns, 0.05f, 1, 64);
				const int align = AnchorPad("Align", c.ChildAlign, false, "Where the children go in the space left");
				if (align >= 0) c.ChildAlign = align;
			}
			if (c.Type != ET::ScrollView) PropertyCheckbox("Clip Children", c.ClipChildren, "What goes out of the box is not seen");
		}

		void DrawText(UE& c) {
			using namespace UI;
			PropertyText("Text", c.Text, true);
			if (!c.Text.empty() && c.Text[0] == '#') {
				if (Localization::Has(c.Text.substr(1))) ImGui::TextDisabled("  %s", Localization::Get(c.Text.substr(1)).c_str());
				else ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "  No translation with this key");
			}
			PropertyAssetPath("Font", c.Font, { ".ttf", ".otf" });
			int builtin = c.Font.empty() ? 0 : c.Font == "Medium" ? 1 : c.Font == "SemiBold" ? 2 : c.Font == "Mono" ? 3 : 4;
			if (PropertyDropdown("Font Style", builtin, std::vector<std::string>{ "Regular", "Medium", "SemiBold", "Mono", "From file" }) && builtin < 4) {
				static const char* names[] = { "", "Medium", "SemiBold", "Mono" };
				c.Font = names[builtin];
			}
			PropertyFloat("Font Size", c.FontSize, 0.5f, 4.0f, 400.0f);
			PropertyDropdown("Align", c.TextAlign, std::vector<std::string>{ "Left", "Center", "Right" });
			PropertyDropdown("Vertical Align", c.TextVAlign, std::vector<std::string>{ "Top", "Middle", "Bottom" });
			PropertyCheckbox("Wrap", c.TextWrap, "Goes on in the next line when it does not fit");
			PropertyCheckbox("Shrink To Fit", c.TextShrink, "Smaller letters when it does not fit (long translations)");
			PropertyFloat("Line Height", c.LineHeight, 0.01f, 0.5f, 4.0f);
			PropertyColorAlpha("Text Color", c.TextColor);
			PropertyFloat("Outline", c.TextOutline, 0.1f, 0.0f, 20.0f);
			if (c.TextOutline > 0.0f) PropertyColorAlpha("Outline Color", c.TextOutlineColor);
		}

		void DrawLook(UE& c) {
			using namespace UI;
			if (c.Type != ET::Text) {
				PropertyColorAlpha("Color", c.Color);
				if (c.IsWidget() && c.Type != ET::Slider) PropertyColorAlpha("Hover", c.HoverColor);
				if (c.Type == ET::Button) PropertyColorAlpha("Pressed", c.PressedColor);
			}
			if (c.IsWidget() || c.Type == ET::ProgressBar || c.Type == ET::ScrollView) PropertyColorAlpha("Accent", c.AccentColor);
			if (c.Type != ET::Text) {
				PropertyDropdown("Gradient", c.Gradient, std::vector<std::string>{ "None", "Vertical", "Horizontal" });
				if (c.Gradient) PropertyColorAlpha("Gradient To", c.GradientColor);
				PropertyFloat("Rounding", c.Rounding, 0.5f, 0.0f, 500.0f);
				PropertyFloat("Border", c.BorderSize, 0.1f, 0.0f, 50.0f);
				if (c.BorderSize > 0.0f) PropertyColorAlpha("Border Color", c.BorderColor);
				PropertyFloat("Shadow", c.ShadowSize, 0.5f, 0.0f, 200.0f);
				if (c.ShadowSize > 0.0f) {
					PropertyDragVec2("Shadow Offset", c.ShadowOffset, 0.5f);
					PropertyColorAlpha("Shadow Color", c.ShadowColor);
				}
				PropertyAssetPath("Image", c.ImagePath, { ".png", ".jpg", ".jpeg", ".tga", ".bmp" });
				if (!c.ImagePath.empty()) {
					PropertyDropdown("Image Mode", c.ImageMode, std::vector<std::string>{ "Stretch", "Fit", "Fill (cropped)", "Nine Slice", "Tile" });
					if (c.ImageMode == 3) PropertyVec4("Slice", c.Slice, "Border of the image that keeps its size, in its pixels: left, top, right, bottom");
					if (c.ImageMode >= 3 || c.FitWidth || c.FitHeight) PropertyFloat("Image Scale", c.ImageScale, 0.01f, 0.01f, 100.0f);
				}
			}
			PropertySlider("Opacity", c.Opacity, 0.0f, 1.0f);
			PropertyFloat("Scale", c.Scale, 0.01f, 0.0f, 20.0f, "Of what is drawn: the layout does not change");
			PropertyFloat("Rotation", c.Rotation, 0.5f, -3600.0f, 3600.0f);
			PropertyDragVec2("Offset", c.Offset, 0.5f);
		}

		void DrawValue(UE& c) {
			using namespace UI;
			if (c.Type == ET::Slider || c.Type == ET::ProgressBar) {
				PropertyFloat("Min", c.MinValue, 0.05f, -1e6f, 1e6f);
				PropertyFloat("Max", c.MaxValue, 0.05f, -1e6f, 1e6f);
				PropertyFloat("Value", c.Value, 0.01f, c.MinValue, c.MaxValue);
			}
			if (c.Type == ET::Slider) PropertyFloat("Step", c.Step, 0.01f, 0.0f, 1e6f, "0: any value");
			if (c.Type == ET::ProgressBar) PropertyDropdown("Fill", c.Fill, std::vector<std::string>{ "To the right", "To the left", "Up", "Down", "Ring" });
			if (c.Type == ET::Toggle) PropertyCheckbox("Checked", c.Checked);
			if (c.Type == ET::Dropdown) {
				PropertyText("Options", c.Options, true);
				PropertyInt("Selected", c.Selected, 0.05f, 0, 1000);
			}
			if (c.Type == ET::Dropdown || c.Type == ET::InputField) PropertyText("Placeholder", c.Placeholder);
			if (c.Type == ET::InputField) {
				PropertyInt("Max Length", c.MaxLength, 0.1f, 0, 10000, "0: no limit");
				PropertyCheckbox("Password", c.Password);
				PropertyCheckbox("Numbers Only", c.NumbersOnly);
			}
		}

		void DrawReactions(UE& c) {
			using namespace UI;
			if (c.Type == ET::Button || c.Type == ET::Toggle) {
				using CA = UE::ClickAction;
				PropertyEnum("On Click", c.Action, { "None (scripts)", "Load Scene", "Pause", "Resume", "Quit Game", "Save Game", "Load Game", "Show Element", "Hide Element", "Toggle Element", "Set Variable", "Set Language" });
				switch (c.Action) {
					case CA::LoadScene: PropertyAssetPath("Scene", c.ActionTarget, { ".lunex" }); break;
					case CA::SaveGame: case CA::LoadGame: PropertyText("Slot", c.ActionTarget); break;
					case CA::ShowElement: case CA::HideElement: case CA::ToggleElement: PropertyText("Element", c.ActionTarget); break;
					case CA::SetVariable: PropertyText("name = value", c.ActionTarget); break;
					case CA::SetLanguage: PropertyText("Language", c.ActionTarget); break;
					default: break;
				}
			}
			if (c.IsWidget()) {
				PropertyFloat("Transition", c.Transition, 0.01f, 0.0f, 5.0f, "Seconds between the looks of its states");
				PropertyFloat("Hover Scale", c.HoverScale, 0.005f, 0.1f, 4.0f);
				PropertyFloat("Press Scale", c.PressScale, 0.005f, 0.1f, 4.0f);
				PropertyAssetPath("Hover Sound", c.HoverSound, { ".luaudio", ".wav", ".ogg", ".mp3", ".flac" });
				PropertyAssetPath("Click Sound", c.ClickSound, { ".luaudio", ".wav", ".ogg", ".mp3", ".flac" });
			}
			PropertyText("Tooltip", c.Tooltip);
			PropertyEnum("Show / Hide", c.Effect, { "At once", "Fade", "Zoom", "Slide from the left", "Slide from the right", "Slide from the top", "Slide from the bottom" });
			if (c.Effect != UE::ShowEffect::None) {
				PropertyFloat("Seconds", c.EffectTime, 0.01f, 0.0f, 10.0f);
				PropertyDropdown("Ease", c.EffectEase, UIEaseNames());
			}
			PropertyCheckbox("Draggable", c.Draggable, "The player can drag it onto a Drop Target");
			PropertyCheckbox("Drop Target", c.DropTarget, "Scripts read what was dropped with ui.OnDrop");
		}

		void DrawData(UE& c) {
			using namespace UI;
			PropertyText("Value", c.ValueBinding);
			PropertyText("Visible If", c.VisibleBinding);
			PropertyText("Enabled If", c.EnabledBinding);
			UI::TextWrapped("Expressions: health / max_health, coins >= 10", UI::TextVariant::Muted);
		}

		void DrawNavigation(UE& c) {
			using namespace UI;
			PropertyCheckbox("Focus First", c.FocusFirst, "Gets the keyboard and the gamepad when its menu appears");
			PropertyText("Up", c.NavUp);
			PropertyText("Down", c.NavDown);
			PropertyText("Left", c.NavLeft);
			PropertyText("Right", c.NavRight);
			UI::TextWrapped("Names of elements. Empty: the nearest one", UI::TextVariant::Muted);
		}
	}

	void DrawUIElement(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<UIElementComponent>("UI Element", entity, [entity](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyEnum("Type", c.Type, { "Panel", "Text", "Image", "Button", "Toggle", "Slider", "Progress Bar", "Input Field", "Scroll View", "Dropdown" });
			const bool text = c.Type != ET::Image && c.Type != ET::Slider && c.Type != ET::ScrollView;
			const bool value = c.Type == ET::Slider || c.Type == ET::ProgressBar || c.Type == ET::Toggle || c.Type == ET::Dropdown || c.Type == ET::InputField;
			if (value) Section("Value", true, [&] { DrawValue(c); });
			if (text) Section("Text", true, [&] { DrawText(c); });
			Section("Place", true, [&] { DrawPlace(entity, c); });
			Section("Children", c.Layout != 0, [&] { DrawChildren(c); });
			Section("Look", true, [&] { DrawLook(c); });
			Section("Behavior", c.Type == ET::Button, [&] { DrawReactions(c); });
			Section("Data", !c.ValueBinding.empty() || !c.VisibleBinding.empty() || !c.EnabledBinding.empty(), [&] { DrawData(c); });
			if (c.IsWidget()) Section("Keyboard and Gamepad", false, [&] { DrawNavigation(c); });
			ComponentDrawer::EndIndent();
		});
	}

	void DrawUICanvas(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<UICanvasComponent>("UI Canvas", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyEnum("Space", c.Space, { "Screen", "World (follows the entity)" });
			PropertyDragVec2(c.Space == UICanvasComponent::SpaceType::Screen ? "Reference Size" : "Size", c.Reference, 1.0f);
			c.Reference = glm::max(c.Reference, glm::vec2(1.0f));
			if (c.Space == UICanvasComponent::SpaceType::Screen) {
				PropertyDropdown("Scale", c.Scale, std::vector<std::string>{ "Fit the screen", "Match the width", "Match the height", "Blend of both", "Pixels (no scale)" },
					"How the units of the design become pixels on other screens");
				if (c.Scale == 3) PropertySlider("Width / Height", c.Blend, 0.0f, 1.0f);
				PropertySlider("Safe Area", c.SafeArea, 0.0f, 0.2f, "%.3f", "Margin kept free on each side of the screen (televisions, notches)");
				PropertyDragInt("Order", c.Order, -1000, 1000);
			}
			else {
				PropertyVec3("Offset", c.WorldOffset);
				PropertyCheckbox("Shrink With Distance", c.ShrinkWithDistance);
				if (c.ShrinkWithDistance) PropertyFloat("Full Size At", c.FullSizeDistance, 0.1f, 0.1f, 1000.0f, "Distance to the camera where it has the size of the design");
				PropertyFloat("Max Distance", c.MaxDistance, 0.5f, 0.0f, 10000.0f, "Not drawn farther away. 0: always");
			}
			PropertyCheckbox("Visible", c.Visible);
			PropertySlider("Opacity", c.Opacity, 0.0f, 1.0f);
			ComponentDrawer::EndIndent();
		});
	}

}
