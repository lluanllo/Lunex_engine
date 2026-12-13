#pragma once

/**
 * @file BodyOwner.h
 * @brief The entity a collision object of the Bullet world belongs to.
 *
 * Kept in the object's user pointer as the entity id + 1, so that the first entity of a scene is not
 * taken for "nobody". Every body, capsule or part of a ragdoll is marked here and read back here.
 */

#include "BulletPhysics.h"

#include <entt.hpp>

#include <cstdint>

namespace Lunex::BodyOwner {

	inline void Set(btCollisionObject& object, entt::entity owner) {
		object.setUserPointer(reinterpret_cast<void*>(static_cast<uintptr_t>(entt::to_integral(owner)) + 1));
	}

	// entt::null when nothing owns it
	inline entt::entity Of(const btCollisionObject* object) {
		const uintptr_t v = object ? reinterpret_cast<uintptr_t>(object->getUserPointer()) : 0;
		return v ? static_cast<entt::entity>(static_cast<entt::id_type>(v - 1)) : entt::entity{ entt::null };
	}

	// Both belong to the same entity (a character and the bones of its ragdoll, for instance)
	inline bool Same(const btCollisionObject* a, const btCollisionObject* b) {
		const entt::entity owner = Of(a);
		return owner != entt::null && owner == Of(b);
	}

}
