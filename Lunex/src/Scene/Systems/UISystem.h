#pragma once

/**
 * @file UISystem.h
 * @brief In-game interface: layout, input, animation and drawing of UICanvasComponent and
 * UIElementComponent
 *
 * Drawn with an ImGui draw list over the game image, so it works the same on every graphics API.
 * The parts are in Lunex/src/Interface: UIBuild (layout of a scene), UIInput, UIDraw; and without a
 * scene, UILayout, UIText (variables, translations) and UITween.
 */

#include "Core/Core.h"
#include "Interface/UITween.h"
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

		// How and where to draw the interface of a scene
		struct View {
			glm::vec2 Min{ 0.0f }, Size{ 0.0f };          // on the screen
			bool Running = false;                         // a game: animations, variables and reactions work
			bool Pointer = false, Keys = false;           // the mouse / the keyboard and gamepads reach it
			uint32_t Highlight = 0xFFFFFFFFu;             // entity with an outline (the selected one)
			const glm::mat4* ViewProjection = nullptr;    // for canvases in the world (else not drawn)
			// Design view of the editor
			float Zoom = 1.0f;                            // pixels of Size per pixel of the screen it stands for
			bool Design = false;                          // canvases in the world at the center
			uint32_t Only = 0xFFFFFFFFu;                  // just this canvas or element, even if it is hidden
			// Editor viewport: of the canvases on the screen, just the one with this element in it (they cover the scene).
			// Null: all of them; an element of no canvas or 0xFFFFFFFF: none. Those in the world, and the elements
			// without a canvas, are always drawn
			const uint32_t* ScreenOf = nullptr;
		};
		static void Render(Scene& scene, ImDrawList* drawList, const View& view);

		// View and projection of the main camera of the scene (for View::ViewProjection in a game)
		static bool GameViewProjection(Scene& scene, glm::mat4& out);

		// Element under a screen position, as it was drawn last (editor picking): invalid when none
		static Entity Pick(Scene& scene, const glm::vec2& mouse);

		// Actions of the clicked widgets since the last call
		static std::vector<Action> ConsumeActions();

		// True while the pointer is over an interactive widget (game input can ignore the click)
		static bool IsPointerOverUI();
		// True while a text is being typed or a list is open (game input can ignore the keys)
		static bool IsTyping();

		static UIElementComponent* Find(Scene& scene, const std::string& name);
		static Entity FindEntity(Scene& scene, const std::string& name);

		// ---- From the game
		// Takes a property of an element (X, Y, Width, Height, Opacity, Scale, Rotation, Offset X, Offset Y,
		// Value, Font Size, Scroll) to a value. A new animation of the same property replaces the old one
		static bool Animate(Scene& scene, const std::string& element, const std::string& property, float to, float seconds,
			UIEase ease = UIEase::Out, float delay = 0.0f, int loops = 1, bool pingPong = false);
		static void StopAnimations(Scene& scene, const std::string& element, const std::string& property = {});
		static bool IsAnimating(Scene& scene, const std::string& element);
		static const std::vector<std::string>& AnimatedProperties();
		static float* Property(UIElementComponent& element, const std::string& name);   // null: it has none with that name

		static void Focus(Scene& scene, const std::string& element);   // "" = none
		static std::string Focused(Scene& scene);

		// A game starts or stops: no variables, animations or focus left from the last one
		static void Reset();

		// Only the canvases and elements of a scene, in a new one (to try the interface in the editor)
		static Ref<Scene> CopyInterface(Scene& scene);
	};

}
