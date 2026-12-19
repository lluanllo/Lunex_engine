#pragma once

/**
 * @file WeightPaintToolbar.h
 * @brief Left side of the viewport in Weight Paint mode: one button per tool (Draw, Blur, Average,
 * Smear, Gradient, Sample), with drawn pictures, like Blender's weight paint toolbar.
 */

#include <glm/glm.hpp>

namespace Lunex {

	class WeightPaintSession;

	class WeightPaintToolbar {
	public:
		void OnImGuiRender(WeightPaintSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, float top, bool enabled);
	};

}
