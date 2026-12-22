#pragma once

/**
 * @file AIComponents.h
 * @brief What makes an entity decide by itself.
 */

#include <map>
#include <memory>
#include <string>

namespace Lunex {

	// Runs a behavior tree (.lubehavior) in Play mode (BehaviorSystem)
	struct BehaviorTreeComponent {
		std::string Tree;                            // relative to the assets when possible
		bool Enabled = true;                         // off: it stops what it was doing
		bool ShowState = false;                      // what it is doing, over the entity (DebugDraw)
		std::map<std::string, std::string> Values;   // exposed values of the blackboard changed on this entity
		std::shared_ptr<void> Runtime;               // AI::BehaviorRun (not serialized, not copied)

		BehaviorTreeComponent() = default;
		BehaviorTreeComponent(const BehaviorTreeComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		BehaviorTreeComponent(BehaviorTreeComponent&&) = default;
		BehaviorTreeComponent& operator=(BehaviorTreeComponent&&) = default;
		BehaviorTreeComponent& operator=(const BehaviorTreeComponent& o) {
			Tree = o.Tree; Enabled = o.Enabled; ShowState = o.ShowState; Values = o.Values;
			Runtime.reset();
			return *this;
		}
	};

}
