#include "stpch.h"
#include "ClothColliders.h"

#include <algorithm>

namespace Lunex::Cloth {

	namespace {
		// More triangles near the cloth than this: Bullet's ray tests (its BVH)
		constexpr size_t kMaxTriangles = 4096;
		constexpr int kMaxCellsPerAxis = 16;

		glm::vec3 FromBt(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		btVector3 ToBt(const glm::vec3& v) { return btVector3(v.x, v.y, v.z); }

		struct TriangleCollector : public btTriangleCallback {
			const btTransform* World = nullptr;
			std::vector<glm::vec3>* Out = nullptr;
			bool Overflow = false;
			void processTriangle(btVector3* triangle, int, int) override {
				if (Out->size() >= kMaxTriangles * 3) { Overflow = true; return; }
				for (int i = 0; i < 3; i++) Out->push_back(FromBt((*World)(triangle[i])));
			}
		};

		// World box in the local space of a transform
		void LocalBounds(const btTransform& inverse, const glm::vec3& mn, const glm::vec3& mx, btVector3& localMin, btVector3& localMax) {
			localMin = btVector3(BT_LARGE_FLOAT, BT_LARGE_FLOAT, BT_LARGE_FLOAT);
			localMax = -localMin;
			for (int i = 0; i < 8; i++) {
				const btVector3 corner = inverse(btVector3(i & 1 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 4 ? mx.z : mn.z));
				localMin.setMin(corner);
				localMax.setMax(corner);
			}
		}

		glm::ivec3 CellOf(const TriangleGrid& grid, const glm::vec3& p) {
			return glm::clamp(glm::ivec3(glm::floor((p - grid.Origin) * grid.InvCell)), glm::ivec3(0), grid.Cells - 1);
		}

		uint32_t CellIndex(const TriangleGrid& grid, const glm::ivec3& c) { return static_cast<uint32_t>((c.z * grid.Cells.y + c.y) * grid.Cells.x + c.x); }

		// Every triangle in each cell its bounds overlap
		void BuildGrid(TriangleGrid& grid, const glm::vec3& mn, const glm::vec3& mx) {
			const glm::vec3 size = glm::max(mx - mn, glm::vec3(1e-3f));
			const float cell = std::max(size.x, std::max(size.y, size.z)) / kMaxCellsPerAxis;
			grid.Origin = mn;
			grid.InvCell = 1.0f / cell;
			grid.Cells = glm::clamp(glm::ivec3(glm::ceil(size / cell)), glm::ivec3(1), glm::ivec3(kMaxCellsPerAxis));
			const size_t cells = static_cast<size_t>(grid.Cells.x) * grid.Cells.y * grid.Cells.z;
			const uint32_t triangles = static_cast<uint32_t>(grid.Corners.size() / 3);
			auto forCells = [&](uint32_t t, auto&& fn) {
				const glm::vec3* c = &grid.Corners[t * 3];
				const glm::ivec3 lo = CellOf(grid, glm::min(c[0], glm::min(c[1], c[2]))), hi = CellOf(grid, glm::max(c[0], glm::max(c[1], c[2])));
				for (int z = lo.z; z <= hi.z; z++) for (int y = lo.y; y <= hi.y; y++) for (int x = lo.x; x <= hi.x; x++) fn(CellIndex(grid, { x, y, z }));
			};
			grid.First.assign(cells + 1, 0);
			for (uint32_t t = 0; t < triangles; t++) forCells(t, [&](uint32_t i) { grid.First[i + 1]++; });
			for (size_t i = 0; i < cells; i++) grid.First[i + 1] += grid.First[i];
			grid.Items.resize(grid.First[cells]);
			std::vector<uint32_t> fill(grid.First.begin(), grid.First.end() - 1);
			for (uint32_t t = 0; t < triangles; t++) forCells(t, [&](uint32_t i) { grid.Items[fill[i]++] = t; });
		}

		void Add(std::vector<Collider>& out, const btCollisionObject* object, const btCollisionShape* shape, const btTransform& xf,
			const glm::vec3& reachMin, const glm::vec3& reachMax, float thickness) {
			Collider c;
			c.Object = object;
			c.Body = btRigidBody::upcast(object);
			c.Shape = shape;
			c.Transform = xf;
			c.Inverse = xf.inverse();
			float d;
			btVector3 n;
			if (PrimitiveDistance(shape, btVector3(0, 0, 0), d, n)) { out.push_back(std::move(c)); return; }

			btVector3 mn, mx;
			shape->getAabb(xf, mn, mx);
			c.BoundsMin = FromBt(mn) - glm::vec3(thickness);
			c.BoundsMax = FromBt(mx) + glm::vec3(thickness);
			c.Type = Collider::Kind::Rays;
			if (shape->isConcave()) {
				TriangleCollector collect;
				collect.World = &xf;
				collect.Out = &c.Triangles.Corners;
				btVector3 localMin, localMax;
				LocalBounds(c.Inverse, reachMin, reachMax, localMin, localMax);
				static_cast<const btConcaveShape*>(shape)->processAllTriangles(&collect, localMin, localMax);
				if (!collect.Overflow) {
					c.Type = Collider::Kind::Triangles;
					BuildGrid(c.Triangles, reachMin - glm::vec3(thickness), reachMax + glm::vec3(thickness));
				}
				else c.Triangles = {};
			}
			out.push_back(std::move(c));
		}

		// Segment against a triangle (both sides): fraction along the segment
		bool SegmentTriangle(const glm::vec3& from, const glm::vec3& dir, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float& t) {
			const glm::vec3 e1 = b - a, e2 = c - a;
			const glm::vec3 p = glm::cross(dir, e2);
			const float det = glm::dot(e1, p);
			if (std::abs(det) < 1e-12f) return false;
			const float inv = 1.0f / det;
			const glm::vec3 s = from - a;
			const float u = glm::dot(s, p) * inv;
			if (u < 0.0f || u > 1.0f) return false;
			const glm::vec3 q = glm::cross(s, e1);
			const float v = glm::dot(dir, q) * inv;
			if (v < 0.0f || u + v > 1.0f) return false;
			t = glm::dot(e2, q) * inv;
			return t >= 0.0f && t <= 1.0f;
		}
	}

	std::vector<Collider> Gather(const std::vector<btCollisionObject*>& objects, const glm::vec3& reachMin, const glm::vec3& reachMax, float thickness) {
		std::vector<Collider> colliders;
		for (const btCollisionObject* object : objects) {
			const btCollisionShape* shape = object->getCollisionShape();
			const btTransform& xf = object->getWorldTransform();
			if (shape->isCompound()) {
				const auto* compound = static_cast<const btCompoundShape*>(shape);
				for (int i = 0; i < compound->getNumChildShapes(); i++)
					Add(colliders, object, compound->getChildShape(i), xf * compound->getChildTransform(i), reachMin, reachMax, thickness);
			}
			else Add(colliders, object, shape, xf, reachMin, reachMax, thickness);
		}
		return colliders;
	}

	bool PrimitiveDistance(const btCollisionShape* shape, const btVector3& p, float& distance, btVector3& normal) {
		switch (shape->getShapeType()) {
			case SPHERE_SHAPE_PROXYTYPE: {
				const float r = static_cast<const btSphereShape*>(shape)->getRadius();
				const float len = p.length();
				normal = len > 1e-6f ? p / len : btVector3(0, 1, 0);
				distance = len - r;
				return true;
			}
			case BOX_SHAPE_PROXYTYPE: {
				const btVector3 h = static_cast<const btBoxShape*>(shape)->getHalfExtentsWithMargin();
				const btVector3 q(btFabs(p.x()) - h.x(), btFabs(p.y()) - h.y(), btFabs(p.z()) - h.z());
				const btVector3 sign(p.x() < 0 ? -1.0f : 1.0f, p.y() < 0 ? -1.0f : 1.0f, p.z() < 0 ? -1.0f : 1.0f);
				if (q.x() <= 0 && q.y() <= 0 && q.z() <= 0) {
					if (q.x() > q.y() && q.x() > q.z()) { normal = btVector3(sign.x(), 0, 0); distance = q.x(); }
					else if (q.y() > q.z()) { normal = btVector3(0, sign.y(), 0); distance = q.y(); }
					else { normal = btVector3(0, 0, sign.z()); distance = q.z(); }
				}
				else {
					const btVector3 o(btMax(q.x(), btScalar(0)) * sign.x(), btMax(q.y(), btScalar(0)) * sign.y(), btMax(q.z(), btScalar(0)) * sign.z());
					distance = o.length();
					normal = distance > 1e-6f ? o / distance : btVector3(0, 1, 0);
				}
				return true;
			}
			case CAPSULE_SHAPE_PROXYTYPE: {
				const auto* c = static_cast<const btCapsuleShape*>(shape);
				const int up = c->getUpAxis();
				btVector3 q = p;
				q[up] -= btClamped(p[up], -c->getHalfHeight(), c->getHalfHeight());
				const float len = q.length();
				btVector3 side(0, 0, 0);
				side[(up + 1) % 3] = 1;
				normal = len > 1e-6f ? q / len : side;
				distance = len - c->getRadius();
				return true;
			}
			case CYLINDER_SHAPE_PROXYTYPE: {
				const auto* c = static_cast<const btCylinderShape*>(shape);
				const int up = c->getUpAxis();
				const btVector3 h = c->getHalfExtentsWithMargin();
				btVector3 radial = p;
				radial[up] = 0;
				const float len = radial.length();
				const float dr = len - h[(up + 1) % 3], dy = btFabs(p[up]) - h[up];
				btVector3 rn(0, 0, 0);
				if (len > 1e-6f) rn = radial / len; else rn[(up + 1) % 3] = 1;
				btVector3 yn(0, 0, 0);
				yn[up] = p[up] < 0 ? -1.0f : 1.0f;
				if (dr <= 0 && dy <= 0) { if (dr > dy) { distance = dr; normal = rn; } else { distance = dy; normal = yn; } }
				else {
					const btVector3 o = rn * btMax(dr, 0.0f) + yn * btMax(dy, 0.0f);
					distance = o.length();
					normal = distance > 1e-6f ? o / distance : yn;
				}
				return true;
			}
			default: return false;
		}
	}

	bool Sweep(const Collider& collider, const glm::vec3& from, const glm::vec3& to, glm::vec3& point, glm::vec3& normal) {
		if (glm::any(glm::lessThan(glm::max(from, to), collider.BoundsMin)) || glm::any(glm::greaterThan(glm::min(from, to), collider.BoundsMax))) return false;

		if (collider.Type == Collider::Kind::Triangles) {
			const TriangleGrid& grid = collider.Triangles;
			if (grid.Items.empty()) return false;
			const glm::vec3 dir = to - from;
			float closest = 2.0f;
			const glm::vec3* hit = nullptr;
			const glm::ivec3 lo = CellOf(grid, glm::min(from, to)), hi = CellOf(grid, glm::max(from, to));
			for (int z = lo.z; z <= hi.z; z++) for (int y = lo.y; y <= hi.y; y++) for (int x = lo.x; x <= hi.x; x++) {
				const uint32_t cell = CellIndex(grid, { x, y, z });
				for (uint32_t i = grid.First[cell]; i < grid.First[cell + 1]; i++) {
					const glm::vec3* c = &grid.Corners[grid.Items[i] * 3];
					float t;
					if (SegmentTriangle(from, dir, c[0], c[1], c[2], t) && t < closest) { closest = t; hit = c; }
				}
			}
			if (!hit) return false;
			point = from + dir * closest;
			const glm::vec3 n = glm::cross(hit[1] - hit[0], hit[2] - hit[0]);
			const float len = glm::length(n);
			normal = len > 1e-12f ? n / len : glm::vec3(0.0f, 1.0f, 0.0f);
			return true;
		}

		btCollisionWorld::ClosestRayResultCallback result(ToBt(from), ToBt(to));
		btCollisionWorld::rayTestSingle(btTransform(btQuaternion::getIdentity(), ToBt(from)), btTransform(btQuaternion::getIdentity(), ToBt(to)),
			const_cast<btCollisionObject*>(collider.Object), collider.Shape, collider.Transform, result);
		if (!result.hasHit()) return false;
		point = FromBt(result.m_hitPointWorld);
		normal = FromBt(result.m_hitNormalWorld);
		return true;
	}

}
