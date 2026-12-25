#pragma once

/**
 * @file SerializationCheck.h
 * @brief Finds what a scene file loses: values that are written but not read back.
 *
 * Two questions, both answered with the serializers themselves, so a new component is covered as
 * soon as it is registered:
 *  - Components: every value of every component is changed, one at a time, read and written again.
 *  - Entities: every entity of a scene is read into an empty scene and written again.
 *
 * A finding is not always a mistake: a reader may clamp a value or drop a path to a file that does
 * not exist. Findings say what went in and what came out.
 */

#include "Core/Core.h"

#include <string>
#include <vector>

namespace Lunex {

	class Scene;

	namespace SerializationCheck {

		struct Report {
			size_t Checked = 0;                  // values (Components) or entities (Entities)
			std::vector<std::string> Findings;
		};

		Report Components();
		Report Entities(const Ref<Scene>& scene);

	}

}
