#pragma once

/**
 * @file SceneLook.h
 * @brief The image settings of a view: those of the project, with the Post Process Zones its camera is in over them.
 */

#include "PostProcessRenderer.h"

namespace Lunex {

	class Scene;

	PostProcessConfig LookFrom(Scene& scene, const glm::vec3& eye);

}
