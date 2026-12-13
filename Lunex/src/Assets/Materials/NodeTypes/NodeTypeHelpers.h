#pragma once

/**
 * @file NodeTypeHelpers.h
 * @brief What the definitions of the material node types share: pin builders, header colors
 * of Blender.
 */

#include "Graph/NodeGraph.h"
#include "Graph/PinBuilders.h"
#include "Assets/Materials/MaterialGraph.h"

#include <glm/glm.hpp>
#include <string>

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;
	using namespace Graph::PinBuilders;

	// Blender node header colors
	inline const glm::vec4 kInput(0.514f, 0.192f, 0.290f, 1.0f);
	inline const glm::vec4 kOutput(0.388f, 0.075f, 0.153f, 1.0f);
	inline const glm::vec4 kShader(0.169f, 0.396f, 0.169f, 1.0f);
	inline const glm::vec4 kTexture(0.475f, 0.275f, 0.114f, 1.0f);
	inline const glm::vec4 kColor(0.427f, 0.412f, 0.153f, 1.0f);
	inline const glm::vec4 kVector(0.235f, 0.235f, 0.514f, 1.0f);
	inline const glm::vec4 kConverter(0.141f, 0.384f, 0.514f, 1.0f);
	inline const glm::vec4 kLegacy(0.30f, 0.30f, 0.30f, 1.0f);

}
