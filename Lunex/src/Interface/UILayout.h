#pragma once

/**
 * @file UILayout.h
 * @brief Where every element of an interface goes: anchors, containers, sizes to the content and
 * scrolling. Works on plain numbers (canvas units), without a window or a scene.
 */

#include <glm/glm.hpp>

#include <functional>
#include <vector>

namespace Lunex::UILayout {

	enum class Container { None = 0, Horizontal, Vertical, Grid };

	struct Node {
		// ---- In its parent
		// Per axis: with min == max the element has its Size, its Pivot at that point of the parent plus
		// Position; with min < max it spans from min to max, Position and Size being the two margins
		glm::vec2 AnchorMin{ 0.5f }, AnchorMax{ 0.5f }, Pivot{ 0.5f };
		glm::vec2 Position{ 0.0f }, Size{ 100.0f };
		bool FitWidth = false, FitHeight = false;   // as big as its content
		// In a container: the share of the free space it takes; stretched anchors fill the other axis
		float Grow = 0.0f;
		bool IgnoreLayout = false;                  // placed by its anchors even in a container

		// ---- Its children
		Container Layout = Container::None;
		glm::vec4 Padding{ 0.0f };                  // left, top, right, bottom
		glm::vec2 Spacing{ 0.0f };
		int ChildAlign = 0;                         // 0-8: column (left, center, right) + row (top, middle, bottom) x 3
		int Columns = 3;                            // Grid
		glm::vec2 Scroll{ 0.0f };                   // moves the children

		// ---- Its own content (text, image): natural size, and height once the width is known
		glm::vec2 Natural{ 0.0f };
		std::function<float(float width)> HeightForWidth;

		std::vector<int> Children;

		// ---- Result
		glm::vec4 Rect{ 0.0f };                     // x, y, width, height
		glm::vec2 Content{ 0.0f };                  // extent of the children (with the padding)
	};

	// Places `root` and everything below it inside `parent` (x, y, width, height)
	void Arrange(std::vector<Node>& nodes, int root, const glm::vec4& parent);

	// The anchors of the nine presets (0-8, left to right and top to bottom) and Stretch (9)
	void Preset(int preset, glm::vec2& min, glm::vec2& max, glm::vec2& pivot);

	// Position and Size that keep `rect` where it is inside `parent` with other anchors (the editor
	// changes anchors without moving the element)
	void KeepRect(const glm::vec4& rect, const glm::vec4& parent, const glm::vec2& min, const glm::vec2& max, const glm::vec2& pivot,
		glm::vec2& position, glm::vec2& size);

	// Units to pixels of a canvas on a screen
	enum class ScaleMode { Fit = 0, MatchWidth, MatchHeight, Blend, Pixels };
	float CanvasScale(ScaleMode mode, const glm::vec2& reference, const glm::vec2& screen, float blend);

	// Focus navigation: the element reached from `from` going to `direction` (unit vector, y down),
	// -1 when there is none. With wrap, past the last one it goes on from the other side
	int Navigate(const std::vector<glm::vec4>& rects, int from, const glm::vec2& direction, bool wrap = true);
}
