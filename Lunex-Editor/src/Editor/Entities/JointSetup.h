#pragma once

/**
 * @file JointSetup.h
 * @brief Ties objects of the scene to each other with joints that are ready to simulate: the bodies and colliders
 * they lack, and the anchor, the axis and the limits that suit the shape of what is tied.
 */

#include "Scene/Components.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex {

	class Scene;

	namespace JointSetup {

		struct LocalBox { glm::vec3 Min{ -0.5f }, Max{ 0.5f }; glm::vec3 Middle() const { return 0.5f * (Min + Max); } glm::vec3 Size() const { return Max - Min; } };
		// Of the mesh of an entity, in its own space (a unit box when it has none)
		LocalBox BoxOf(Entity entity);

		struct Kind { const char* Name; const char* Help; JointComponent::JointType Type; };
		const std::vector<Kind>& Kinds();

		// A body with a collider that fits, when it has none
		void EnsureBody(Entity entity, bool moves);
		// `entity` hangs from `to` (null: from the world, where it is)
		void Join(Scene& scene, Entity entity, Entity to, JointComponent::JointType type);
		// Each to the one that is nearest, from `first` on: links of a chain, planks of a bridge
		void Chain(Scene& scene, std::vector<Entity> links, Entity first);

		// Where the joint is and what it turns about, in the world
		glm::vec3 AnchorOf(Scene& scene, Entity entity);
		glm::vec3 AxisOf(Scene& scene, Entity entity);

	}

}
