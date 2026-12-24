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

	// A body that only follows an animated bone (Ragdoll at rest with Hit Boxes): it never meets another one of these
	inline constexpr int kHitBox = 0x48495442;
	inline void SetHitBox(btCollisionObject& object, bool hitBox) { object.setUserIndex(hitBox ? kHitBox : -1); }
	inline bool IsHitBox(const btCollisionObject* object) { return object && object->getUserIndex() == kHitBox; }

	// Both belong to the same entity (a character and the bones of its ragdoll, for instance)
	inline bool Same(const btCollisionObject* a, const btCollisionObject* b) {
		const entt::entity owner = Of(a);
		return owner != entt::null && owner == Of(b);
	}

}
