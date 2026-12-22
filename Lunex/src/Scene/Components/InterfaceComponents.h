#pragma once

/**
 * @file InterfaceComponents.h
 * @brief Game interface: the canvas (how it adapts to the screen) and its elements (buttons, text,
 * containers, sliders...), drawn over the game view by UISystem.
 */

#include "Core/Core.h"
#include <glm/glm.hpp>
#include <string>

namespace Lunex {

	class Texture2D;

	// ========================================================================
	// CANVAS
	// ========================================================================

	// Root of a group of elements (its children). It decides the units they are placed in and where the
	// group is drawn. Elements without a canvas above them use one of 1920x1080 fitted to the screen.
	struct UICanvasComponent {
		enum class SpaceType { Screen = 0, World };   // World: follows the entity on the screen (health bars, names)

		SpaceType Space = SpaceType::Screen;
		glm::vec2 Reference{ 1920.0f, 1080.0f };     // size of the screen the design was made for
		int Scale = 0;                               // UILayout::ScaleMode
		float Blend = 0.5f;                          // Scale = Blend: 0 width, 1 height
		float SafeArea = 0.0f;                       // margin kept free on each side (part of the screen)
		int Order = 0;                               // canvases with a higher one are drawn over the others
		bool Visible = true;
		float Opacity = 1.0f;
		// World space
		glm::vec3 WorldOffset{ 0.0f, 1.0f, 0.0f };
		bool ShrinkWithDistance = true;
		float FullSizeDistance = 5.0f;               // meters where a unit is a pixel of the reference screen
		float MaxDistance = 0.0f;                    // not drawn farther away (0: always)
	};

#define LNX_UI_CANVAS_FIELDS(F) F(Reference) F(Scale) F(Blend) F(SafeArea) F(Order) F(Visible) F(Opacity) F(WorldOffset) F(ShrinkWithDistance) F(FullSizeDistance) F(MaxDistance)

	// ========================================================================
	// ELEMENTS
	// ========================================================================

	// What an element is doing now
	struct UIElementStateData {
		bool Hovered = false, Pressed = false, Clicked = false, Changed = false;
		bool Focused = false;                        // has the keyboard / gamepad
		bool Editing = false;                        // Input Field: typing. Dropdown: open
		bool Submitted = false;                      // Input Field: Enter
		std::string Dropped;                         // element dropped on it this frame
		glm::vec4 Rect{ 0.0f };                      // last screen rect (x, y, w, h), before Scale / Rotation
		glm::vec4 ParentRect{ 0.0f };                // the one its anchors refer to
		glm::vec4 ClipRect{ 0.0f };                  // x0, y0, x1, y1
		glm::mat3 ToScreen{ 1.0f };                  // Scale / Rotation / Offset of it and its parents
		float UnitScale = 1.0f;                      // pixels per canvas unit
		int DrawIndex = -1;                          // order of the last frame, -1: not drawn
		glm::vec2 Scroll{ 0.0f }, ScrollTo{ 0.0f }, Content{ 0.0f };   // canvas units
		float Shown = -1.0f;                         // show / hide animation, 0..1 (-1: not started)
		glm::vec4 StateColor{ -1.0f };               // color on its way to the one of its state
		float StateScale = 1.0f;
		float HoverTime = 0.0f;
		int Caret = -1;                              // Input Field, in bytes (-1: the end)
		glm::vec2 Drag{ 0.0f };                      // moved by the pointer (Draggable), pixels
	};

	// Copies of an element (play, undo, duplicate) start clean
	struct UIElementState : UIElementStateData {
		UIElementState() = default;
		UIElementState(const UIElementState&) : UIElementStateData() {}
		UIElementState(UIElementState&&) = default;
		UIElementState& operator=(const UIElementState&) { static_cast<UIElementStateData&>(*this) = UIElementStateData(); return *this; }
		UIElementState& operator=(UIElementState&&) = default;
	};

	// A widget (UISystem). Positions and sizes are units of its canvas. Children are laid out
	// inside the rect of their parent, by their anchors or by the parent's Layout.
	struct UIElementComponent : UIElementState {
		enum class ElementType { Panel = 0, Text, Image, Button, Toggle, Slider, ProgressBar, InputField, ScrollView, Dropdown };
		enum class AnchorPreset { TopLeft = 0, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight, Stretch, Custom };
		enum class ClickAction { None = 0, LoadScene, Pause, Resume, QuitGame, SaveGame, LoadGame, ShowElement, HideElement, ToggleElement, SetVariable, SetLanguage };
		enum class ShowEffect { None = 0, Fade, Zoom, SlideLeft, SlideRight, SlideUp, SlideDown };

		ElementType Type = ElementType::Panel;

		// ---- Place
		AnchorPreset Anchor = AnchorPreset::Center;
		glm::vec2 AnchorMin{ 0.5f }, AnchorMax{ 0.5f }, Pivot{ 0.5f };   // Custom
		glm::vec2 Position{ 0.0f };                // offset from the anchor (stretched: margins left/top)
		glm::vec2 Size{ 300.0f, 80.0f };           // (stretched: margins right/bottom)
		int Order = 0;
		bool Visible = true;
		bool Interactable = true;
		bool FitWidth = false, FitHeight = false;  // as big as its content
		float Grow = 0.0f;                         // in a container: share of the free space
		bool IgnoreLayout = false;                 // in a container: placed by its anchors

		// ---- Children
		int Layout = 0;                            // UILayout::Container
		glm::vec4 Padding{ 0.0f };                 // left, top, right, bottom
		glm::vec2 Spacing{ 10.0f };
		int ChildAlign = 0;                        // 0-8, as the anchors
		int Columns = 3;
		bool ClipChildren = false;

		// ---- Text. "{score}" shows a variable, "#menu.play" the translation of that key
		std::string Text;
		std::string Font;                          // .ttf / .otf of the project; "", "Medium", "SemiBold", "Mono": the engine's
		float FontSize = 32.0f;
		int TextAlign = 1;                         // 0 left, 1 center, 2 right
		int TextVAlign = 1;                        // 0 top, 1 middle, 2 bottom
		bool TextWrap = false;
		bool TextShrink = false;                   // smaller when it does not fit
		float LineHeight = 1.2f;
		glm::vec4 TextColor{ 1.0f };
		float TextOutline = 0.0f;
		glm::vec4 TextOutlineColor{ 0.0f, 0.0f, 0.0f, 1.0f };

		// ---- Look
		glm::vec4 Color{ 0.10f, 0.11f, 0.13f, 0.85f };
		glm::vec4 HoverColor{ 0.20f, 0.22f, 0.26f, 0.95f };
		glm::vec4 PressedColor{ 0.06f, 0.07f, 0.08f, 0.95f };
		glm::vec4 AccentColor{ 0.95f, 0.55f, 0.15f, 1.0f };   // fill of sliders / bars / toggles, focus
		int Gradient = 0;                          // 0 none, 1 to the bottom, 2 to the right
		glm::vec4 GradientColor{ 0.0f, 0.0f, 0.0f, 0.85f };
		float Rounding = 10.0f;
		float BorderSize = 0.0f;
		glm::vec4 BorderColor{ 1.0f, 1.0f, 1.0f, 0.4f };
		float ShadowSize = 0.0f;
		glm::vec2 ShadowOffset{ 0.0f, 6.0f };
		glm::vec4 ShadowColor{ 0.0f, 0.0f, 0.0f, 0.5f };
		std::string ImagePath;
		int ImageMode = 0;                         // 0 stretch, 1 fit, 2 fill (cropped), 3 nine slice, 4 tile
		glm::vec4 Slice{ 16.0f };                  // nine slice: border of the image in its pixels (left, top, right, bottom)
		float ImageScale = 1.0f;                   // nine slice / tile: units per pixel of the image

		// ---- Drawn moved, with its children (does not change the layout)
		float Opacity = 1.0f;
		float Scale = 1.0f;
		float Rotation = 0.0f;                     // degrees
		glm::vec2 Offset{ 0.0f };

		// ---- Value
		float Value = 0.5f, MinValue = 0.0f, MaxValue = 1.0f;
		float Step = 0.0f;                         // Slider: 0 = free
		int Fill = 0;                              // Progress Bar: 0 right, 1 left, 2 up, 3 down, 4 clockwise (ring)
		bool Checked = false;
		std::string Options;                       // Dropdown: one per line
		int Selected = 0;
		std::string Placeholder;                   // Input Field when empty
		int MaxLength = 0;                         // 0: no limit
		bool Password = false;
		bool NumbersOnly = false;

		// ---- Reactions
		float Transition = 0.08f;                  // seconds between the colors of the states
		float HoverScale = 1.0f, PressScale = 1.0f;
		std::string HoverSound, ClickSound;        // sound asset or audio event
		std::string Tooltip;
		ShowEffect Effect = ShowEffect::None;      // when Visible changes
		float EffectTime = 0.25f;
		int EffectEase = 2;                        // UIEase
		bool Draggable = false, DropTarget = false;

		// ---- Data: expressions with variables ("health / 100", "coins >= 10")
		std::string ValueBinding;                  // a plain variable name is also written back
		std::string VisibleBinding, EnabledBinding;

		// ---- Keyboard / gamepad. Empty: the nearest element in that direction
		bool FocusFirst = false;                   // gets the focus when it appears
		std::string NavUp, NavDown, NavLeft, NavRight;

		// ---- Without scripts: what a click does
		ClickAction Action = ClickAction::None;
		std::string ActionTarget;                  // scene path, save slot, element, "variable = expression", language

		// Loaded files (kept by the copies)
		Ref<Texture2D> RuntimeImage;
		std::string LoadedImage;

		bool IsWidget() const {
			return Type == ElementType::Button || Type == ElementType::Toggle || Type == ElementType::Slider || Type == ElementType::InputField || Type == ElementType::Dropdown;
		}
	};

#define LNX_UI_FIELDS(F) F(AnchorMin) F(AnchorMax) F(Pivot) F(Position) F(Size) F(Order) F(Visible) F(Interactable) F(FitWidth) F(FitHeight) F(Grow) F(IgnoreLayout) \
	F(Layout) F(Padding) F(Spacing) F(ChildAlign) F(Columns) F(ClipChildren) \
	F(Text) F(Font) F(FontSize) F(TextAlign) F(TextVAlign) F(TextWrap) F(TextShrink) F(LineHeight) F(TextColor) F(TextOutline) F(TextOutlineColor) \
	F(Color) F(HoverColor) F(PressedColor) F(AccentColor) F(Gradient) F(GradientColor) F(Rounding) F(BorderSize) F(BorderColor) F(ShadowSize) F(ShadowOffset) F(ShadowColor) \
	F(ImagePath) F(ImageMode) F(Slice) F(ImageScale) F(Opacity) F(Scale) F(Rotation) F(Offset) \
	F(Value) F(MinValue) F(MaxValue) F(Step) F(Fill) F(Checked) F(Options) F(Selected) F(Placeholder) F(MaxLength) F(Password) F(NumbersOnly) \
	F(Transition) F(HoverScale) F(PressScale) F(HoverSound) F(ClickSound) F(Tooltip) F(EffectTime) F(EffectEase) F(Draggable) F(DropTarget) \
	F(ValueBinding) F(VisibleBinding) F(EnabledBinding) F(FocusFirst) F(NavUp) F(NavDown) F(NavLeft) F(NavRight) F(ActionTarget)

}
