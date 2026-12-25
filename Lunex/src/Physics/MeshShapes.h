#pragma once

/**
 * @file MeshShapes.h
 * @brief The collision shapes made from models. Bodies of the same model at the same scale share one,
 * and a scene that loads in the background has them made before its bodies exist (SceneLoader).
 *
 * Main thread, except Make. A shape lives as long as somebody holds it, and is never changed after it was made.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>
#include <memory>

class btCollisionShape;

namespace Lunex {

	class Model;

	namespace MeshShapes {
		// Which shape: the model, its scale and the kind
		struct Key {
			Ref<Model> Source;
			glm::vec3 Scale{ 1.0f };
			bool Convex = false;
		};
		// Null: the model has no vertices. Generated models are rebuilt in place: make theirs with ColliderComponent
		std::shared_ptr<btCollisionShape> Get(const Key& key);
		// The two halves of Get. Make: any thread, does not look at the ones there are. Add: the one to use, this or the
		// one somebody made meanwhile
		std::shared_ptr<btCollisionShape> Make(const Key& key);
		std::shared_ptr<btCollisionShape> Add(const Key& key, std::shared_ptr<btCollisionShape> shape);
	}

}
