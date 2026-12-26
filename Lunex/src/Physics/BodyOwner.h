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

	// Pieces of something that broke, in the user index 3 (the 1 and the 2 are taken by hit boxes and groups of pieces).
	// Light: it does not mind other light ones (DestructibleComponent::PiecesCollide). Settled: it hardly moves
	inline constexpr int kPiece = 0x50494540, kLightPiece = kPiece | 1, kSettledPiece = 2;
	inline bool IsPiece(const btCollisionObject* object) { return object && (object->getUserIndex3() & ~3) == kPiece; }
	inline bool IsLightPiece(const btCollisionObject* object) { return IsPiece(object) && (object->getUserIndex3() & 1); }
	inline bool IsSettledPiece(const btCollisionObject* object) { return IsPiece(object) && (object->getUserIndex3() & kSettledPiece); }
	inline void SetSettled(btCollisionObject& piece, bool settled) { piece.setUserIndex3(settled ? piece.getUserIndex3() | kSettledPiece : piece.getUserIndex3() & ~kSettledPiece); }

	// The skin of a soft body (SoftBodySystem): rays and characters find it, and it touches no body of the world by itself
	inline constexpr int kSoft = 0x534F4654;
	inline void SetSoft(btCollisionObject& object) { object.setUserIndex3(kSoft); }
	inline bool IsSoft(const btCollisionObject* object) { return object && object->getUserIndex3() == kSoft; }

	// The surface of snow or sand (LooseGroundSystem), that touches no body of the world by itself. Its top is what rays
	// and cloths find; the other one is what is hard enough to walk on, only for characters
	inline constexpr int kLooseTop = 0x4C4F4F30, kLooseFirm = 0x4C4F4F31;
	inline void SetLoose(btCollisionObject& object, bool firm) { object.setUserIndex3(firm ? kLooseFirm : kLooseTop); }
	inline bool IsLooseTop(const btCollisionObject* object) { return object && object->getUserIndex3() == kLooseTop; }
	inline bool IsLooseFirm(const btCollisionObject* object) { return object && object->getUserIndex3() == kLooseFirm; }
	inline bool IsLoose(const btCollisionObject* object) { return IsLooseTop(object) || IsLooseFirm(object); }

	// How far a single piece gets from its origin, kept in its shape in tenths of a millimetre; not known: anywhere
	inline void SetPieceReach(btCollisionShape& shape, float meters) { shape.setUserIndex(static_cast<int>(meters * 1e4f) + 1); }
	inline float PieceReach(const btCollisionObject* piece) { const int reach = piece->getCollisionShape()->getUserIndex(); return reach > 0 ? static_cast<float>(reach) * 1e-4f : 1e6f; }

	// Both belong to the same entity (a character and the bones of its ragdoll, for instance)
	inline bool Same(const btCollisionObject* a, const btCollisionObject* b) {
		const entt::entity owner = Of(a);
		return owner != entt::null && owner == Of(b);
	}

}
