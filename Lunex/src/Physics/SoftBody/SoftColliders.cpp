#include "stpch.h"
#include "SoftColliders.h"

#include <BulletCollision/NarrowPhaseCollision/btGjkEpa2.h>

#include <algorithm>
#include <limits>

namespace Lunex {

	namespace {
		// How far under a face of a mesh a point is still taken for one that has come in through it
		constexpr float kDeep = 0.12f;

		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		btVector3 Bt(const glm::vec3& v) { return btVector3(v.x, v.y, v.z); }

		struct PrimitiveCollider : SoftCollider {
			const Cloth::Collider* Of = nullptr;
			bool Touch(const glm::vec3&, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const override {
				float distance;
				btVector3 n;
				if (!Cloth::PrimitiveDistance(Of->Shape, Of->Inverse * Bt(now), distance, n) || distance >= thickness) return false;
				normal = Glm(Of->Transform.getBasis() * n);
				depth = thickness - distance;
				return true;
			}
		};

		struct HullCollider : SoftCollider {
			const Cloth::Collider* Of = nullptr;
			bool Touch(const glm::vec3&, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const override {
				btGjkEpaSolver2::sResults result;
				const btScalar distance = btGjkEpaSolver2::SignedDistance(Bt(now), thickness, static_cast<const btConvexShape*>(Of->Shape), Of->Transform, result);
				if (!(distance < 0.0f) || !(result.normal.length2() > 0.5f)) return false;
				normal = Glm(result.normal);
				depth = -distance;
				return true;
			}
		};

		// The rays of Bullet: meshes with too many triangles around
		struct RayCollider : SoftCollider {
			const Cloth::Collider* Of = nullptr;
			bool Touch(const glm::vec3& before, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const override {
				const glm::vec3 move = now - before;
				const float length = glm::length(move);
				const glm::vec3 way = length > 1e-6f ? move / length : glm::vec3(0.0f, -1.0f, 0.0f);
				glm::vec3 point;
				if (!Cloth::Sweep(*Of, before - way * (thickness + 0.02f), now + way * thickness, point, normal)) return false;
				if (glm::dot(normal, way) > 0.0f) normal = -normal;
				depth = glm::dot(point + normal * thickness - now, normal);
				return depth > 0.0f;
			}
		};

		struct TriangleCollider : SoftCollider {
			const Cloth::Collider* Of = nullptr;
			bool Touch(const glm::vec3& before, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const override {
				const Cloth::TriangleGrid& grid = Of->Triangles;
				if (grid.First.empty()) return false;
				const glm::vec3 lo = glm::min(before, now) - thickness, hi = glm::max(before, now) + glm::vec3(thickness);
				const auto cellOf = [&](const glm::vec3& p) { return glm::ivec3(glm::floor((p - grid.Origin) * grid.InvCell)); };
				// (a face a little over it counts: it may have been pushed under it)
				const glm::ivec3 a = cellOf(lo - kDeep), b = cellOf(hi + kDeep);
				if (glm::any(glm::lessThan(b, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(a, grid.Cells))) return false;
				const glm::ivec3 from = glm::max(a, glm::ivec3(0)), to = glm::min(b, grid.Cells - 1);
				depth = std::numeric_limits<float>::max();
				for (int z = from.z; z <= to.z; z++) for (int y = from.y; y <= to.y; y++) for (int x = from.x; x <= to.x; x++) {
					const size_t cell = (static_cast<size_t>(z) * grid.Cells.y + y) * grid.Cells.x + x;
					for (uint32_t i = grid.First[cell]; i < grid.First[cell + 1]; i++) {
						const glm::vec3* t = &grid.Corners[static_cast<size_t>(grid.Items[i]) * 3];
						glm::vec3 n = glm::cross(t[1] - t[0], t[2] - t[0]);
						const float size = glm::length(n);
						if (size < 1e-12f) continue;
						n /= size;
						float was = glm::dot(before - t[0], n), is = glm::dot(now - t[0], n);
						if (was < -kDeep) { n = -n; was = -was; is = -is; }   // it lives on its other side
						const float in = thickness - is;
						if (in <= 0.0f || in >= depth || (is < -kDeep && was < 0.0f)) continue;
						// Over the triangle, where it is or where it went through
						const glm::vec3 at = was > 0.0f && is < 0.0f ? before + (now - before) * (was / (was - is)) : now - n * is;
						if (glm::distance(ClosestOnTriangle(at, t[0], t[1], t[2]), at) > 0.002f) continue;
						depth = in;
						normal = n;
					}
				}
				return depth < std::numeric_limits<float>::max();
			}
		};
	}

	SoftColliderSet GatherSoftColliders(const std::vector<btCollisionObject*>& objects, const glm::vec3& min, const glm::vec3& max, float thickness) {
		SoftColliderSet set;
		set.Shapes = Cloth::Gather(objects, min, max, thickness);
		const auto add = [&](auto collider, const Cloth::Collider& shape) {
			collider->Of = &shape;
			btVector3 lo, hi;
			shape.Shape->getAabb(shape.Transform, lo, hi);
			collider->Min = Glm(lo) - (thickness + kDeep);
			collider->Max = Glm(hi) + glm::vec3(thickness + kDeep);
			// Bullet multiplies both frictions, and 0.5 is what a body has: that one is "like any other"
			collider->Friction = std::clamp(static_cast<float>(shape.Object->getFriction()) * 2.0f, 0.0f, 2.0f);
			set.Colliders.push_back(std::move(collider));
			set.Objects.push_back(shape.Object);
		};
		for (const Cloth::Collider& shape : set.Shapes) {
			if (shape.Type == Cloth::Collider::Kind::Primitive) add(std::make_unique<PrimitiveCollider>(), shape);
			else if (shape.Type == Cloth::Collider::Kind::Triangles) add(std::make_unique<TriangleCollider>(), shape);
			else if (shape.Shape->isConvex()) add(std::make_unique<HullCollider>(), shape);
			else add(std::make_unique<RayCollider>(), shape);
		}
		return set;
	}

}
