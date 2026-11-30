#pragma once

/**
 * @file UISystem.h
 * @brief In-game interface: layout, input and drawing of UIElementComponent
 *
 * Drawn with an ImGui draw list over the game image, so it works the same on every graphics API.
 */

#include "Core/Core.h"
#include "Scene/Components.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

struct ImDrawList;

namespace Lunex {

	class Scene;
	class Entity;

	class UISystem {
	public:
		static constexpr float kReferenceWidth = 1920.0f, kReferenceHeight = 1080.0f;

		struct Action { UIElementComponent::ClickAction Type; std::string Target; };

		// Draws the interface of `scene` inside a screen rect. With `interactive` the widgets react to the
		// mouse / keyboard and their actions are queued.
		static void Render(Scene& scene, ImDrawList* drawList, const glm::vec2& rectMin, const glm::vec2& rectSize, bool interactive, uint32_t highlight = 0xFFFFFFFFu);

		// Element under a screen position (editor picking): invalid entity when none
		static Entity Pick(Scene& scene, const glm::vec2& mouse);

		// Actions of the clicked widgets since the last call
		static std::vector<Action> ConsumeActions();

		// True while the pointer is over an interactive widget (game input can ignore the click)
		static bool IsPointerOverUI();

		static UIElementComponent* Find(Scene& scene, const std::string& name);
	};

}
