#pragma once

/**
 * @file ClothColliders.h
 * @brief What a cloth collides with during one step, read from the Bullet world.
 *
 * Primitives (sphere, box, capsule, cylinder) are tested by signed distance. Mesh shapes
 * (triangle meshes, planes, heightfields) give their triangles near the cloth once per step, in a
 * small grid, and particles sweep their motion against the triangles of the cells they cross.
 * Other shapes (hulls), and meshes with too many triangles near the cloth, sweep with Bullet ray
 * tests.
 */

#include <btBulletDynamicsCommon.h>
#include <glm/glm.hpp>

#include <vector>

namespace Lunex::Cloth {

	// Triangles in world space (three corners each) and a uniform grid over them: cell -> triangles
	struct TriangleGrid {
		std::vector<glm::vec3> Corners;
		glm::vec3 Origin{ 0.0f };
		float InvCell = 1.0f;
		glm::ivec3 Cells{ 0 };
		std::vector<uint32_t> First;      // per cell (+1): where its triangles start in Items
		std::vector<uint32_t> Items;      // triangle indices
	};

	struct Collider {
		enum class Kind { Primitive, Triangles, Rays };

		Kind Type = Kind::Primitive;
		const btCollisionObject* Object = nullptr;
		const btRigidBody* Body = nullptr;            // null: not a rigid body
		const btCollisionShape* Shape = nullptr;      // a compound's child, or the object's shape
		btTransform Transform, Inverse;               // of the shape, in world space
		glm::vec3 BoundsMin{ 0.0f }, BoundsMax{ 0.0f };   // world bounds grown by the thickness (sweeps)
		TriangleGrid Triangles;                       // Kind::Triangles
	};

	// The colliders of `objects` (compounds flattened) that particles inside `reachMin`..`reachMax` may touch
	std::vector<Collider> Gather(const std::vector<btCollisionObject*>& objects, const glm::vec3& reachMin, const glm::vec3& reachMax, float thickness);

	// Signed distance of a point to a primitive in its local space. False: not a primitive
	bool PrimitiveDistance(const btCollisionShape* shape, const btVector3& p, float& distance, btVector3& normal);

	// First point where the segment meets a mesh or hull collider, with the surface normal there
	// (either side: the caller orients it)
	bool Sweep(const Collider& collider, const glm::vec3& from, const glm::vec3& to, glm::vec3& point, glm::vec3& normal);

}
