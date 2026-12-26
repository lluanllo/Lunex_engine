#include "stpch.h"
#include "PhysicsQuery.h"

#include "Gameplay/DebugDraw.h"
#include "Gameplay/GameplayTags.h"
#include "Physics/CastContact.h"
#include "Physics/Physics.h"
#include "Physics/PhysicsUtils.h"
#include "Scene/Scene.h"
#include "Scene/Systems/PhysicsSystem3D.h"
#include "Scene/Systems/RagdollSystem.h"

#include <algorithm>
#include <memory>

namespace Lunex::PhysicsQuery {

	namespace {
		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }

		btDiscreteDynamicsWorld* World(Scene& scene) {
			if (auto* system = scene.GetSystem<PhysicsSystem3D>()) system->EnsureStarted(scene.GetMode());
			PhysicsWorld* w = PhysicsCore::Get().GetWorld();
			return w ? w->GetDynamicsWorld() : nullptr;
		}

		// Which bodies count for a query
		struct Accepts {
			Scene& Owner;
			const Filter& F;
			std::vector<entt::entity> Ignored;

			Accepts(Scene& scene, const Filter& filter) : Owner(scene), F(filter) { if (filter.Ignore) Add(filter.Ignore, 0); }
			void Add(Entity e, int depth) {
				Ignored.push_back(static_cast<entt::entity>(e));
				if (depth < 64) for (Entity child : Owner.GetChildren(e)) Add(child, depth + 1);
			}
			Entity OwnerOf(const btCollisionObject* o) const {
				const entt::entity owner = BodyOwner::Of(o);
				if (owner == entt::null) return {};
				Entity e{ owner, &Owner };
				return Owner.IsEntityValid(e) ? e : Entity{};
			}
			bool operator()(const btBroadphaseProxy* proxy) const {
				if (!(static_cast<uint32_t>(proxy->m_collisionFilterGroup) & F.Layers)) return false;
				const auto* o = static_cast<const btCollisionObject*>(proxy->m_clientObject);
				if (!F.Triggers && !o->hasContactResponse()) return false;
				if (!Ignored.empty() && std::find(Ignored.begin(), Ignored.end(), BodyOwner::Of(o)) != Ignored.end()) return false;
				if (F.Tag.empty()) return true;
				const Entity e = OwnerOf(o);
				return e && GameplayTags::Has(e, F.Tag);
			}
		};

		struct Found { const btCollisionObject* Object; float Fraction; glm::vec3 Point, Normal; int Triangle = -1; };

		struct RayAll : btCollisionWorld::RayResultCallback {
			const Accepts& Accept;
			btVector3 From, To;
			bool All;
			std::vector<Found> Hits;
			RayAll(const Accepts& accept, const btVector3& from, const btVector3& to, bool all) : Accept(accept), From(from), To(to), All(all) {}
			bool needsCollision(btBroadphaseProxy* proxy) const override { return Accept(proxy); }
			btScalar addSingleResult(btCollisionWorld::LocalRayResult& r, bool worldNormal) override {
				const btVector3 n = worldNormal ? r.m_hitNormalLocal : r.m_collisionObject->getWorldTransform().getBasis() * r.m_hitNormalLocal;
				if (!All) { Hits.clear(); m_closestHitFraction = r.m_hitFraction; }
				m_collisionObject = r.m_collisionObject;
				Hits.push_back({ r.m_collisionObject, r.m_hitFraction, Glm(From.lerp(To, r.m_hitFraction)), Glm(n), PhysicsUtils::TriangleOf(r.m_localShapeInfo) });
				return All ? 1.0f : r.m_hitFraction;
			}
		};

		struct SweepAll : btCollisionWorld::ConvexResultCallback {
			const Accepts& Accept;
			glm::vec3 Direction;
			bool All;
			std::vector<Found> Hits;
			SweepAll(const Accepts& accept, const glm::vec3& direction, bool all) : Accept(accept), Direction(direction), All(all) {}
			bool needsCollision(btBroadphaseProxy* proxy) const override { return Accept(proxy); }
			btScalar addSingleResult(btCollisionWorld::LocalConvexResult& r, bool worldNormal) override {
				const btVector3 n = worldNormal ? r.m_hitNormalLocal : r.m_hitCollisionObject->getWorldTransform().getBasis() * r.m_hitNormalLocal;
				if (!Opposes(Glm(n), Direction)) return m_closestHitFraction;      // it slides along it
				if (!All) { Hits.clear(); m_closestHitFraction = r.m_hitFraction; }
				Hits.push_back({ r.m_hitCollisionObject, r.m_hitFraction, Glm(r.m_hitPointLocal), Glm(n), PhysicsUtils::TriangleOf(r.m_localShapeInfo) });
				return All ? 1.0f : r.m_hitFraction;
			}
		};

		struct Touching : btCollisionWorld::ContactResultCallback {
			const Accepts& Accept;
			const btCollisionObject* Self;
			std::vector<Found> Hits;       // Fraction: the distance between surfaces (negative: inside)
			Touching(const Accepts& accept, const btCollisionObject* self) : Accept(accept), Self(self) {}
			bool needsCollision(btBroadphaseProxy* proxy) const override { return Accept(proxy); }
			btScalar addSingleResult(btManifoldPoint& p, const btCollisionObjectWrapper* a, int, int, const btCollisionObjectWrapper* b, int, int) override {
				if (p.getDistance() > 0.0f) return 0.0f;
				const bool first = a->getCollisionObject() == Self;
				const btCollisionObject* other = (first ? b : a)->getCollisionObject();
				Hits.push_back({ other, p.getDistance(), Glm(first ? p.getPositionWorldOnB() : p.getPositionWorldOnA()), Glm(p.m_normalWorldOnB) * (first ? 1.0f : -1.0f) });
				return 0.0f;
			}
		};

		std::unique_ptr<btConvexShape> Make(const Shape& s) {
			const glm::vec3 size = glm::max(s.Size, glm::vec3(0.001f));
			if (s.Type == Shape::Kind::Box) return std::make_unique<btBoxShape>(Bt(size));
			if (s.Type == Shape::Kind::Capsule) return std::make_unique<btCapsuleShape>(size.x, std::max(size.y - 2.0f * size.x, 0.001f));
			return std::make_unique<btSphereShape>(size.x);
		}
		btTransform Pose(const Shape& s, const glm::vec3& at) { return btTransform(btQuaternion(s.Rotation.x, s.Rotation.y, s.Rotation.z, s.Rotation.w), Bt(at)); }

		std::vector<Found> Inside(btDiscreteDynamicsWorld& world, btConvexShape& shape, const btTransform& pose, const Accepts& accept) {
			btCollisionObject probe;
			probe.setCollisionShape(&shape);
			probe.setWorldTransform(pose);
			Touching touching(accept, &probe);
			world.contactTest(&probe, touching);
			return std::move(touching.Hits);
		}

		// The closest hit of every entity, in order
		std::vector<Hit> Sorted(std::vector<Found>& found, const Accepts& accept, float distance) {
			std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.Fraction < b.Fraction; });
			std::vector<Hit> hits;
			std::vector<const void*> seen;
			for (const Found& f : found) {
				const Entity owner = accept.OwnerOf(f.Object);
				const void* key = owner ? reinterpret_cast<const void*>(static_cast<uintptr_t>(static_cast<uint32_t>(owner)) * 2 + 1) : f.Object;
				if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
				seen.push_back(key);
				hits.push_back({ owner, f.Point, f.Normal, f.Fraction * distance, !f.Object->hasContactResponse(), RagdollSystem::BoneOf(owner, f.Object), f.Triangle });
			}
			return hits;
		}

		const glm::vec3 kMiss(0.95f, 0.35f, 0.3f), kHit(0.35f, 0.95f, 0.45f);

		void DrawShape(const Shape& s, const glm::vec3& at, const glm::vec3& color, float seconds) {
			if (s.Type == Shape::Kind::Box) DebugDraw::Box(at, s.Size, s.Rotation, color, seconds);
			else if (s.Type == Shape::Kind::Capsule) DebugDraw::Capsule(at, s.Size.x, s.Size.y, s.Rotation, color, seconds);
			else if (s.Type == Shape::Kind::Sphere) DebugDraw::Sphere(at, s.Size.x, color, seconds);
		}
	}

	std::vector<Hit> Cast(Scene& scene, const Shape& shape, const glm::vec3& from, const glm::vec3& direction, float distance, const Filter& filter, bool all) {
		btDiscreteDynamicsWorld* world = World(scene);
		const float length = glm::length(direction);
		if (!world || length < 1e-6f || distance <= 0.0f) return {};
		const glm::vec3 d = direction / length, to = from + d * distance;
		const Accepts accept(scene, filter);

		std::vector<Hit> hits;
		if (shape.Type == Shape::Kind::Ray) {
			RayAll ray(accept, Bt(from), Bt(to), all);
			world->rayTest(ray.From, ray.To, ray);
			hits = Sorted(ray.Hits, accept, distance);
		}
		else {
			const auto convex = Make(shape);
			std::vector<Found> found = Inside(*world, *convex, Pose(shape, from), accept);
			const glm::vec3 half = glm::max(shape.Size, glm::vec3(0.001f));
			const float smallest = shape.Type == Shape::Kind::Box ? std::min({ half.x, half.y, half.z }) : half.x;
			std::erase_if(found, [&](const Found& f) { return !StopsAtStart(f.Normal, d, -f.Fraction, smallest); });
			// (a sweep does not always report what it starts in)
			for (Found& f : found) f.Fraction = 0.0f;
			if (found.empty() || all) {
				SweepAll sweep(accept, d, all);
				world->convexSweepTest(convex.get(), Pose(shape, from), Pose(shape, to), sweep, 0.0f);
				found.insert(found.end(), sweep.Hits.begin(), sweep.Hits.end());
			}
			hits = Sorted(found, accept, distance);
		}
		if (!all && hits.size() > 1) hits.resize(1);

		if (filter.Draw > 0.0f) {
			const glm::vec3 color = hits.empty() ? kMiss : kHit;
			const glm::vec3 end = hits.empty() || all ? to : from + d * hits[0].Distance;
			DebugDraw::Arrow(from, end, color, filter.Draw);
			DrawShape(shape, end, color, filter.Draw);
			for (const Hit& h : hits) DebugDraw::Point(h.Point, kHit, filter.Draw);
		}
		return hits;
	}

	std::vector<Hit> Overlap(Scene& scene, const Shape& shape, const glm::vec3& center, const Filter& filter) {
		btDiscreteDynamicsWorld* world = World(scene);
		if (!world) return {};
		const Accepts accept(scene, filter);
		const auto convex = Make(shape);
		std::vector<Found> found = Inside(*world, *convex, Pose(shape, center), accept);
		std::vector<Hit> hits = Sorted(found, accept, 1.0f);
		for (Hit& h : hits) h.Distance = glm::distance(center, h.Point);
		std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.Distance < b.Distance; });
		if (filter.Draw > 0.0f) {
			DrawShape(shape, center, hits.empty() ? kMiss : kHit, filter.Draw);
			for (const Hit& h : hits) DebugDraw::Point(h.Point, kHit, filter.Draw);
		}
		return hits;
	}

}
