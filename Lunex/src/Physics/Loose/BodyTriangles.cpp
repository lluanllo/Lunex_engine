#include "stpch.h"
#include "BodyTriangles.h"

#include <BulletCollision/CollisionShapes/btShapeHull.h>
#include <btBulletDynamicsCommon.h>

namespace Lunex {

	namespace {
		constexpr size_t kMostCorners = 3 * 4096;

		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }

		void Add(const btCollisionShape& shape, const btTransform& place, std::vector<glm::vec3>& out) {
			if (shape.isCompound()) {
				const auto& all = static_cast<const btCompoundShape&>(shape);
				for (int i = 0; i < all.getNumChildShapes(); i++) Add(*all.getChildShape(i), place * all.getChildTransform(i), out);
				return;
			}
			if (shape.getShapeType() == BOX_SHAPE_PROXYTYPE) {
				const btVector3 h = static_cast<const btBoxShape&>(shape).getHalfExtentsWithMargin();
				static constexpr int kFaces[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
				glm::vec3 c[8];
				for (int i = 0; i < 8; i++) c[i] = Glm(place * btVector3((i & 1) ? h.x() : -h.x(), (i & 2) ? h.y() : -h.y(), (i & 4) ? h.z() : -h.z()));
				for (const auto& f : kFaces) out.insert(out.end(), { c[f[0]], c[f[1]], c[f[2]], c[f[0]], c[f[2]], c[f[3]] });
				return;
			}
			if (shape.isConvex()) {
				btShapeHull hull(static_cast<const btConvexShape*>(&shape));
				if (!hull.buildHull(shape.getMargin())) return;
				for (int i = 0; i < hull.numIndices(); i++) out.push_back(Glm(place * hull.getVertexPointer()[hull.getIndexPointer()[i]]));
				return;
			}
			if (shape.isConcave() && shape.getShapeType() != STATIC_PLANE_PROXYTYPE) {
				struct Take : btTriangleCallback {
					const btTransform& Place;
					std::vector<glm::vec3>& Out;
					Take(const btTransform& place, std::vector<glm::vec3>& out) : Place(place), Out(out) {}
					void processTriangle(btVector3* t, int, int) override { if (Out.size() < kMostCorners) for (int i = 0; i < 3; i++) Out.push_back(Glm(Place * t[i])); }
				} take(place, out);
				btVector3 lo, hi;
				shape.getAabb(btTransform::getIdentity(), lo, hi);
				static_cast<const btConcaveShape&>(shape).processAllTriangles(&take, lo, hi);
			}
		}
	}

	std::vector<glm::vec3> TrianglesOf(const btCollisionShape& shape) {
		std::vector<glm::vec3> out;
		Add(shape, btTransform::getIdentity(), out);
		return out;
	}

}
