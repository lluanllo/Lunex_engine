#pragma once

/**
 * @file PhysicsQuery.h
 * @brief Questions to the 3D physics world: what a ray or a moving shape meets, and what is inside
 * a shape. With filters: layers, gameplay tag, an entity to ignore (with everything below it) and
 * whether triggers count.
 *
 * Every entity appears once in a result, the closest hit first.
 */

#include "Physics/PhysicsLayers.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <string>
#include <vector>

namespace Lunex {

	class Scene;

	namespace PhysicsQuery {

		struct Filter {
			uint32_t Layers = PhysicsLayers::kAll;
			std::string Tag;              // gameplay tags (GameplayTags::Has); empty: any entity
			Entity Ignore;                // with its children
			bool Triggers = false;
			float Draw = 0.0f;            // > 0: DebugDraw shows the query and what it found, for these seconds
		};

		struct Shape {
			enum class Kind { Ray = 0, Sphere, Box, Capsule };
			Kind Type = Kind::Ray;
			glm::vec3 Size{ 0.5f };       // Sphere: radius in x. Box: half extents. Capsule: radius in x, whole height in y
			glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };

			static Shape Sphere(float radius) { return { Kind::Sphere, glm::vec3(radius) }; }
			static Shape Box(const glm::vec3& half, const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) { return { Kind::Box, half, rotation }; }
			static Shape Capsule(float radius, float height, const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) { return { Kind::Capsule, { radius, height, radius }, rotation }; }
		};

		struct Hit {
			Entity Target;                // empty: a body that belongs to nobody
			glm::vec3 Point{ 0.0f }, Normal{ 0.0f, 1.0f, 0.0f };
			float Distance = 0.0f;        // that the ray or the shape travelled
			bool Trigger = false;
			std::string Bone;             // whose hit box it is (Ragdoll component with Hit Boxes)
			int Triangle = -1;            // of its mesh collider (casts); what it is made of there: FootstepSystem::SurfaceAt
		};

		// Along `direction` (any length) up to `distance` meters. `all`: everything on the way, else the first thing.
		// What a shape already touches where it starts is at distance 0, if it is in its way: a wall that it only
		// brushes does not hide what is ahead (CastContact.h)
		std::vector<Hit> Cast(Scene& scene, const Shape& shape, const glm::vec3& from, const glm::vec3& direction, float distance, const Filter& filter = {}, bool all = false);
		// What touches the shape at `center`
		std::vector<Hit> Overlap(Scene& scene, const Shape& shape, const glm::vec3& center, const Filter& filter = {});

	}

}
