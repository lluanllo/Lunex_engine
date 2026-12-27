#pragma once

/**
 * @file PostProcessValueUI.h
 * @brief The control of an image setting by its description (PostProcessField): the settings of the project and those of
 * a Post Process Zone are drawn the same way.
 */

namespace Lunex { struct PostProcessField; }

#include <glm/glm.hpp>

namespace Lunex::UI {

	// Only the control, as wide as what is left of the row. True when it changed
	bool PostProcessValue(const PostProcessField& field, glm::vec3& value);

}
