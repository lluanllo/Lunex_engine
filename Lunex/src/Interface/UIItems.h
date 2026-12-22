#pragma once

/**
 * @file UIItems.h
 * @brief The interface of a scene ready to draw: one item per visible element, in drawing order
 * (shared by UIBuild, UIInput and UIDraw; not for other code).
 */

#include "Scene/Systems/UISystem.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace Lunex::GameUI {

	using Element = UIElementComponent;
	using ET = UIElementComponent::ElementType;

	struct Item {
		entt::entity Handle = entt::null;
		Element* E = nullptr;
		uint64_t ID = 0;
		int Parent = -1;                 // item above it
		int End = 0;                     // one past its last descendant
		int Canvas = 0;
		glm::vec4 Rect{ 0.0f };          // pixels, before the transform
		glm::vec4 Clip{ 0.0f };          // pixels: x0, y0, x1, y1
		glm::mat3 ToScreen{ 1.0f };
		bool Transformed = false;
		float Opacity = 1.0f;
		float Unit = 1.0f;               // pixels per canvas unit
		bool Enabled = true;             // it and its parents
		bool Leaving = false;            // hidden, still drawn by its hide animation
		bool Appeared = false;           // not drawn in the last frame
		std::string Text;                // translated and with the variables replaced

		glm::vec2 ToLocal(const glm::vec2& screen) const { return Transformed ? glm::vec2(glm::inverse(ToScreen) * glm::vec3(screen, 1.0f)) : screen; }
		bool Contains(const glm::vec2& screen) const;
		bool Widget() const { return Enabled && !Leaving && (E->IsWidget() || E->Draggable); }
	};

	// ---- UIBuild
	std::vector<Item> Build(Scene& scene, const UISystem::View& view, float dt);

	ImFont* FontOf(const Element& e);
	struct Line { const char* Begin; const char* End; float Width; };
	std::vector<Line> BreakLines(ImFont* font, float size, const std::string& text, float wrap);
	// Margin of a text inside its element (canvas units)
	glm::vec4 TextMargin(const Element& e);
	std::vector<std::string> OptionsOf(const Element& e);

	// ---- UIInput
	struct Focus { uint64_t ID = 0; bool Show = false, ByKeys = false; };   // ByKeys: the mouse has not moved since
	Focus& FocusState();
	struct Input { bool OverWidget = false, Typing = false; };
	Input React(Scene& scene, std::vector<Item>& items, const UISystem::View& view, float dt, std::vector<UISystem::Action>& actions);
	// Open list of a dropdown: rect of all of it and height of a row (pixels, before the transform)
	struct PopupBox { glm::vec4 Rect{ 0.0f }; float Row = 1.0f; int Shown = 0; };
	PopupBox DropdownBox(const Item& item, const UISystem::View& view);

	// ---- UIDraw
	void Draw(ImDrawList* dl, std::vector<Item>& items, const UISystem::View& view);
	// Where the knob of a ScrollView is (pixels); false when everything fits
	bool ScrollBar(const Item& item, glm::vec4& track, glm::vec4& knob);
}
