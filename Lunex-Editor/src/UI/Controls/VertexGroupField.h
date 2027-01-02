#pragma once

/**
 * @file VertexGroupField.h
 * @brief A row that picks a vertex group of an entity's mesh, for what uses one (particles, cloth, hair).
 */

#include "Core/Core.h"
#include "Scene/Entity.h"

#include <string>

namespace Lunex {
	class Model;
}

namespace Lunex::UI {

	// The mesh the groups of an entity are made for: its own, not what a modifier or a simulation shows in its place
	Ref<Model> VertexGroupModel(Entity entity);

	// A dropdown with "None" and the groups of `of`, and an Invert toggle when asked for. Its button paints the group, or makes
	// one and paints it: every vertex of a new one starts with `fresh`. True when changed
	bool VertexGroupField(const char* label, std::string& group, bool* invert, Entity of, const char* help, Entity user = {}, float fresh = 0.0f);

}
