#pragma once

/**
 * @file InterfaceComponents.h
 * @brief Game interface elements (buttons, text, sliders...) drawn over the game view.
 */

#include "Core/Core.h"
#include <glm/glm.hpp>
#include <string>

namespace Lunex {

	class Texture2D;

	// ========================================================================
	// GAME UI
	// ========================================================================

	// Widget of the in-game interface (UISystem). Positions and sizes are pixels of a 1920x1080
	// screen, scaled to the viewport. Children are laid out inside the rect of their parent.
	struct UIElementComponent {
		enum class ElementType { Panel = 0, Text, Image, Button, Toggle, Slider, ProgressBar, InputField };
		enum class AnchorPreset { TopLeft = 0, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight, Stretch };
		enum class ClickAction { None = 0, LoadScene, Pause, Resume, QuitGame, SaveGame, LoadGame, ShowElement, HideElement, ToggleElement };

		ElementType Type = ElementType::Panel;
		AnchorPreset Anchor = AnchorPreset::Center;
		glm::vec2 Position{ 0.0f };                // offset from the anchor (Stretch: margins left/top)
		glm::vec2 Size{ 300.0f, 80.0f };           // (Stretch: margins right/bottom)
		int Order = 0;
		bool Visible = true;
		bool Interactable = true;

		std::string Text;
		float FontSize = 32.0f;
		int TextAlign = 1;                         // 0 left, 1 center, 2 right
		glm::vec4 TextColor{ 1.0f };

		glm::vec4 Color{ 0.10f, 0.11f, 0.13f, 0.85f };
		glm::vec4 HoverColor{ 0.20f, 0.22f, 0.26f, 0.95f };
		glm::vec4 PressedColor{ 0.06f, 0.07f, 0.08f, 0.95f };
		glm::vec4 AccentColor{ 0.95f, 0.55f, 0.15f, 1.0f };   // fill of sliders / bars / toggles
		float Rounding = 10.0f;
		float BorderSize = 0.0f;
		glm::vec4 BorderColor{ 1.0f, 1.0f, 1.0f, 0.4f };
		std::string ImagePath;

		float Value = 0.5f, MinValue = 0.0f, MaxValue = 1.0f;
		bool Checked = false;

		// Without scripts: what a click does
		ClickAction Action = ClickAction::None;
		std::string ActionTarget;                  // scene path, save slot or element name

		// Runtime (not serialized, not copied)
		bool Hovered = false, Pressed = false, Clicked = false, Changed = false, Focused = false;
		glm::vec4 Rect{ 0.0f };                    // last screen rect (x, y, w, h)
		Ref<Texture2D> RuntimeImage;
		std::string LoadedImage;

		UIElementComponent() = default;
		UIElementComponent(const UIElementComponent& o) { *this = o; }
		UIElementComponent& operator=(const UIElementComponent& o) {
			Type = o.Type; Anchor = o.Anchor; Position = o.Position; Size = o.Size; Order = o.Order; Visible = o.Visible; Interactable = o.Interactable;
			Text = o.Text; FontSize = o.FontSize; TextAlign = o.TextAlign; TextColor = o.TextColor; Color = o.Color; HoverColor = o.HoverColor;
			PressedColor = o.PressedColor; AccentColor = o.AccentColor; Rounding = o.Rounding; BorderSize = o.BorderSize; BorderColor = o.BorderColor;
			ImagePath = o.ImagePath; Value = o.Value; MinValue = o.MinValue; MaxValue = o.MaxValue; Checked = o.Checked; Action = o.Action; ActionTarget = o.ActionTarget;
			Hovered = Pressed = Clicked = Changed = Focused = false;
			RuntimeImage = o.RuntimeImage; LoadedImage = o.LoadedImage;
			return *this;
		}
	};

#define LNX_UI_FIELDS(F) F(Position) F(Size) F(Order) F(Visible) F(Interactable) F(Text) F(FontSize) F(TextAlign) F(TextColor) F(Color) F(HoverColor) F(PressedColor) \
	F(AccentColor) F(Rounding) F(BorderSize) F(BorderColor) F(ImagePath) F(Value) F(MinValue) F(MaxValue) F(Checked) F(ActionTarget)

}
