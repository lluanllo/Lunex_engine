#pragma once

/**
 * @file GameplayTags.h
 * @brief Labels of entities with levels separated by dots. Asking for "Enemy" finds "Enemy" and
 * "Enemy.Flying"; asking for "Enemy.Flying" does not find "Enemy". Upper and lower case are the same.
 * A question may name several separated by commas: any of them is enough.
 */

#include "Scene/Entity.h"

#include <string>
#include <vector>

namespace Lunex {

	class Scene;

	namespace GameplayTags {

		// Does an entity with `tag` count as a `wanted` one?
		bool Matches(const std::string& tag, const std::string& wanted);
		// "  Enemy . Flying " -> "Enemy.Flying"; empty when nothing is left
		std::string Clean(const std::string& tag);

		bool Has(Entity entity, const std::string& wanted);
		// False when it had it already / did not have it
		bool Add(Entity entity, const std::string& tag);
		// Takes away the ones that match ("Enemy" also removes "Enemy.Flying")
		bool Remove(Entity entity, const std::string& wanted);

		std::vector<Entity> Find(Scene& scene, const std::string& wanted);
		// The closest one to a point, up to `radius` meters (0: anywhere)
		Entity Nearest(Scene& scene, const std::string& wanted, const glm::vec3& to, float radius = 0.0f, Entity except = {});
		// Every tag used in the scene, sorted
		std::vector<std::string> Used(Scene& scene);

	}

}
