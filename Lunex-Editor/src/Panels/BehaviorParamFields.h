#pragma once

/**
 * @file BehaviorParamFields.h
 * @brief The settings of a behavior tree node (AI::Param) as fields: numbers or keys, keys of the
 * blackboard by type, values of the type of a key, tags, sounds, other trees.
 */

#include "AI/BehaviorTree.h"

#include <string>

namespace Lunex {

	class Scene;

	namespace BehaviorFields {

		// All the settings of a node; true when one changed. `scene`: where tags and names are looked for
		bool DrawParams(AI::BehaviorTree& tree, Graph::Node& node, Scene* scene, float width);

		// A name that no key of the tree has
		std::string FreeKeyName(const AI::BehaviorTree& tree, const std::string& base);
		// What a new key of a type is called
		const char* NameFor(const std::string& type);

	}

}
