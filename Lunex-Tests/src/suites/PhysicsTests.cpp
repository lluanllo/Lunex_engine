// Physics: the Offset of a collider. The shape is where the offset says, the entity stays where it was put,
// and a dynamic body turns around the center of its collider
#include "../Suite.h"
#include "stpch.h"
#include "Physics/BodyHold.h"
#include "Physics/BodyOwner.h"
#include "Physics/CastContact.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/PhysicsUtils.h"
#include "Physics/Components/ColliderComponent.h"
#include "Physics/Components/RigidBodyComponent.h"

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstdio>

namespace Suite_Physics {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}
	bool Near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f) { return glm::length(a - b) < eps; }   // (NaN fails)

	// A box with an offset, as PhysicsSystem3D::CreateBodyFor makes it
	struct Box {
		PhysicsWorld& World;
		ColliderComponent Collider;
		RigidBodyComponent Body;

		Box(PhysicsWorld& world, const glm::vec3& half, const glm::vec3& offset, const glm::vec3& at, const glm::quat& turn, float mass, bool kinematic = false) : World(world) {
			Collider.CreateBoxShape(half);
			Collider.SetOffset(offset);
			PhysicsMaterial material;
			material.Mass = mass;
			material.IsStatic = mass <= 0.0f && !kinematic;
			material.IsKinematic = kinematic;
			Body.Create(&world, &Collider, material, at, turn);
		}
		~Box() { Body.Destroy(&World); }
	};

	const glm::quat kStraight(1.0f, 0.0f, 0.0f, 0.0f);

	bool HitsAt(PhysicsWorld& world, const glm::vec3& center) {   // from both sides along X, 5 m away
		const auto a = world.Raycast(center - glm::vec3(5, 0, 0), center), b = world.Raycast(center + glm::vec3(5, 0, 0), center);
		return a.Hit && b.Hit;
	}

	void Static() {
		PhysicsWorld world;
		Box post(world, { 0.2f, 1.0f, 0.2f }, { 0, 1, 0 }, { 3, 0, 0 }, kStraight, 0.0f);   // its origin at the foot
		Check(HitsAt(world, { 3, 1.8f, 0 }), "a post with its origin at the foot is hit near its top");
		Check(!world.Raycast({ -2, -0.5f, 0 }, { 8, -0.5f, 0 }).Hit, "and there is nothing below its foot");
		Check(Near(post.Body.GetPosition(), { 3, 0, 0 }), "the entity stays at the foot");

		// Lying down: the offset turns with the entity
		Box lying(world, { 0.2f, 1.0f, 0.2f }, { 0, 1, 0 }, { 0, 5, 0 }, glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0)), 0.0f);
		Check(HitsAt(world, { 0, 5, 1.8f }), "the offset turns with the entity");
		Check(!world.Raycast({ -5, 5, -0.5f }, { 5, 5, -0.5f }).Hit, "and is not on the other side");
	}

	void Kinematic() {
		PhysicsWorld world;
		Box gate(world, { 1, 1, 0.1f }, { 0, 1, 0 }, { 0, 0, 0 }, kStraight, 0.0f, true);
		Check(world.Raycast({ 0, 1, -5 }, { 0, 1, 5 }).Hit, "a closed gate stops");
		gate.Body.SetTransform({ 0, 2.5f, 0 }, kStraight);
		for (int i = 0; i < 5; i++) world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(!world.Raycast({ 0, 1, -5 }, { 0, 1, 5 }).Hit, "and lifted, it lets through");
		Check(world.Raycast({ 0, 4, -5 }, { 0, 4, 5 }).Hit, "it is above");
		Check(Near(gate.Body.GetPosition(), { 0, 2.5f, 0 }, 1e-5f), "the entity is where it was moved");
		gate.Body.SetPosition({ 1, 0, 0 });
		Check(Near(gate.Body.GetPosition(), { 1, 0, 0 }, 1e-5f), "SetPosition places the entity");
		const glm::quat turn = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1, 2, 3)));
		gate.Body.SetRotation(turn);
		Check(Near(gate.Body.GetPosition(), { 1, 0, 0 }, 1e-5f), "SetRotation turns it around the entity");
		Check(std::abs(glm::dot(gate.Body.GetRotation(), turn)) > 1.0f - 1e-5f, "and gives that rotation");
		const btTransform frame = gate.Body.GetEntityFrame();
		Check(Near(PhysicsUtils::GetPosition(frame), { 1, 0, 0 }, 1e-4f), "the entity can be found from the body");
	}

	void Platform() {
		PhysicsWorld world;
		Box platform(world, { 1.5f, 0.1f, 1.5f }, { 0, 0, 0 }, { 0, 0, 0 }, kStraight, 0.0f, true);
		Box crate(world, { 0.2f, 0.2f, 0.2f }, { 0, 0, 0 }, { 0, 0.3f, 0 }, kStraight, 5.0f);
		for (int i = 1; i <= 180; i++) {
			platform.Body.SetPosition({ 0.6f * static_cast<float>(std::max(i - 60, 0)) / 60.0f, 0, 0 });
			world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		}
		Check(std::abs(platform.Body.GetRigidBody()->getLinearVelocity().x() - 0.6f) < 0.02f, "a platform that is moved has a velocity");
		Check(std::abs(crate.Body.GetPosition().x - 1.2f) < 0.15f, "and carries what is on it");
		for (int i = 0; i < 300; i++) world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(!platform.Body.GetRigidBody()->isActive() && !crate.Body.GetRigidBody()->isActive(), "still for a while, both sleep");
	}

	void Dynamic() {
		PhysicsWorld world;
		Box ground(world, { 20, 0.5f, 20 }, { 0, -0.5f, 0 }, { 0, 0, 0 }, kStraight, 0.0f);   // its top at 0
		Box barrel(world, { 0.3f, 0.5f, 0.3f }, { 0, 0.5f, 0 }, { 0, 1, 0 }, kStraight, 5.0f);
		Box plain(world, { 0.3f, 0.5f, 0.3f }, { 0, 0, 0 }, { 4, 1.5f, 0 }, kStraight, 5.0f);
		for (int i = 0; i < 240; i++) world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		const glm::vec3 at = barrel.Body.GetPosition(), reference = plain.Body.GetPosition();
		Check(std::abs(at.y) < 0.06f, "a barrel with its origin at the foot stands on the ground");
		Check(std::abs((reference.y - at.y) - 0.5f) < 0.02f, "like the one with its origin in the middle");
		Check(glm::length(glm::vec2(at.x, at.z)) < 0.02f, "without sliding away");

		// Spinning freely, the center of the collider keeps still and the entity goes around it
		PhysicsWorld space;
		space.SetGravity(glm::vec3(0.0f));
		Box rod(space, { 0.1f, 1.0f, 0.1f }, { 0, 1, 0 }, { 0, 0, 0 }, kStraight, 1.0f);
		rod.Body.SetDamping(0.0f, 0.0f);
		rod.Body.SetAngularVelocity({ 0, 0, 3 });
		float farthest = 0.0f, moved = 0.0f;
		for (int i = 0; i < 90; i++) {
			space.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
			const glm::vec3 center = rod.Body.GetPosition() + rod.Body.GetRotation() * glm::vec3(0, 1, 0);
			farthest = std::max(farthest, glm::length(center - glm::vec3(0, 1, 0)));
			moved = std::max(moved, glm::length(rod.Body.GetPosition()));
		}
		Check(farthest < 0.01f, "a body turns around the center of its collider");
		Check(moved > 1.0f, "and the entity goes around it");
	}

	// Hit boxes of a crowd: the pairs between them are never made, those with the rest are
	void HitBoxes() {
		PhysicsWorld world;
		Box a(world, { 0.2f, 0.2f, 0.2f }, { 0, 0, 0 }, { 0, 0, 0 }, kStraight, 0.0f, true), b(world, { 0.2f, 0.2f, 0.2f }, { 0, 0, 0 }, { 0.1f, 0, 0 }, kStraight, 0.0f, true);
		auto pairs = [&] { return world.GetDynamicsWorld()->getBroadphase()->getOverlappingPairCache()->getNumOverlappingPairs(); };
		world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(pairs() == 1, "two kinematic bodies are a pair");
		auto mark = [&](Box& box) {
			btRigidBody* body = box.Body.GetRigidBody();
			world.RemoveRigidBody(body);
			BodyOwner::SetHitBox(*body, true);
			world.AddRigidBody(body, 1, -1);   // (as the layers do: Bullet's own groups would part them already)
		};
		mark(a);
		mark(b);
		world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(pairs() == 0, "two hit boxes are not");
		// The level: triangles that neither move nor can be pushed by a hit box
		btTriangleMesh triangles;
		triangles.addTriangle(btVector3(-5, 0, -5), btVector3(5, 0, -5), btVector3(0, 0, 5));
		btBvhTriangleMeshShape shape(&triangles, true);
		btRigidBody level(btRigidBody::btRigidBodyConstructionInfo(0.0f, nullptr, &shape));
		level.setCollisionFlags(level.getCollisionFlags() | btCollisionObject::CF_STATIC_OBJECT);
		world.AddRigidBody(&level, 1, -1);
		world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(pairs() == 0, "nor a hit box and the triangles of the level");
		world.RemoveRigidBody(&level);
		level.setCollisionFlags(level.getCollisionFlags() | btCollisionObject::CF_NO_CONTACT_RESPONSE);
		world.AddRigidBody(&level, 1, -1);
		world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(pairs() == 2, "a trigger with that shape meets them");
		world.RemoveRigidBody(&level);

		Box ball(world, { 0.2f, 0.2f, 0.2f }, { 0, 0, 0 }, { 0.05f, 0.1f, 0 }, kStraight, 1.0f);
		world.StepSimulation(1.0f / 60.0f, 1, 1.0f / 60.0f);
		Check(pairs() == 2, "a body that falls on them meets both");
		Check(HitsAt(world, { 0, 0, 0 }), "and a shot hits them");
	}

	// What stops a cast that starts touching something (PhysicsQuery::Cast)
	void Casts() {
		using namespace PhysicsQuery;
		const glm::vec3 ahead(0, 0, -1);
		Check(!StopsAtStart({ 1, 0, 0 }, ahead, 0.002f, 0.4f), "a wall at the side does not stop it");
		Check(!StopsAtStart({ 0, 0, -1 }, ahead, 0.002f, 0.4f), "nor the one behind");
		Check(StopsAtStart({ 0, 0, 1 }, ahead, 0.0f, 0.4f), "the one ahead does");
		Check(StopsAtStart(glm::normalize(glm::vec3(1, 0, 0.1f)), ahead, 0.0f, 0.4f), "also at a slant");
		Check(StopsAtStart({ 1, 0, 0 }, ahead, 0.2f, 0.4f), "and what it starts deep inside of, always");
	}

	// A shape made once, for two bodies: it lives as long as one of them does
	void SharedShape() {
		const std::vector<glm::vec3> v = { { -5, 0, -5 }, { -5, 0, 5 }, { 5, 0, 5 }, { 5, 0, -5 } };
		std::shared_ptr<btCollisionShape> shape = ColliderComponent::MakeTriangleMesh(v, { 0, 1, 2, 0, 2, 3 });
		const std::weak_ptr<btCollisionShape> alive = shape;
		auto a = std::make_unique<ColliderComponent>(), b = std::make_unique<ColliderComponent>();
		a->UseShape(shape, ColliderComponent::ShapeType::TriangleMesh);
		b->UseShape(std::move(shape), ColliderComponent::ShapeType::TriangleMesh);
		Check(a->GetShape() == b->GetShape(), "two bodies, one shape");
		a.reset();
		Check(!alive.expired() && b->IsValid(), "one goes, the shape stays");
		btTransform at = btTransform::getIdentity();
		btVector3 lo, hi;
		b->GetShape()->getAabb(at, lo, hi);
		Check(hi.x() > 4.9f && hi.x() < 5.2f, "with its triangles");
		b.reset();
		Check(alive.expired(), "and goes with the last one");
	}

	// A ray says which triangle of a mesh it hit: what it is made of there
	void WhichTriangle() {
		PhysicsWorld world;
		ColliderComponent mesh;
		mesh.UseShape(ColliderComponent::MakeTriangleMesh({ { -5, 0, -5 }, { -5, 0, 5 }, { 5, 0, 5 }, { 5, 0, -5 } }, { 0, 1, 2, 0, 2, 3 }), ColliderComponent::ShapeType::TriangleMesh);
		PhysicsMaterial still;
		still.Mass = 0.0f;
		still.IsStatic = true;
		RigidBodyComponent floor;
		floor.Create(&world, &mesh, still, glm::vec3(0.0f), kStraight);
		Box box(world, glm::vec3(0.5f), {}, { 0, 10, 0 }, kStraight, 0.0f);
		const auto at = [&world](const glm::vec3& from) { return world.Raycast(from, from - glm::vec3(0, 5, 0)); };
		const auto first = at({ -3, 2, 3 }), second = at({ 3, 2, -3 }), top = at({ 0, 12, 0 });
		Check(first.Hit && first.Triangle == 0 && second.Hit && second.Triangle == 1, "which triangle of a mesh a ray hit");
		Check(top.Hit && top.Triangle == -1, "a box has none");
		floor.Destroy(&world);
	}

	void Steps(btDiscreteDynamicsWorld& world, int count, BodyPull* pull = nullptr) {
		for (int i = 0; i < count; i++) {
			if (pull) pull->Begin(world, 1.0f / 60.0f);
			world.stepSimulation(1.0f / 60.0f, 0);
			if (pull) pull->End(world);
		}
	}

	void Held() {
		PhysicsWorld world;
		auto& bullet = *world.GetDynamicsWorld();
		Box floor(world, { 20, 0.5f, 20 }, {}, { 0, -0.5f, 0 }, kStraight, 0.0f);
		for (const float mass : { 0.5f, 20.0f, 900.0f }) {
			Box box(world, glm::vec3(0.5f), {}, { 0, 0.5f, 0 }, kStraight, mass);
			Steps(bullet, 30);
			BodyPull pull;
			pull.Take(bullet, *box.Body.GetRigidBody(), { 0, 1, 0 });   // by the middle of its top
			Check(std::abs(pull.Mass() - mass) < mass * 1e-3f, "what is held weighs what it weighs");
			pull.Target = { 1, 4, 0 };
			Steps(bullet, 120, &pull);
			Check(Near(pull.At(), { 1, 4, 0 }, 0.05f), "whatever it weighs, it is lifted to where the hand is");
			Check(bullet.getNumConstraints() == 0, "nothing of the hand stays in the world between steps");
			pull.Drop();
			Steps(bullet, 180);
			Check(std::abs(box.Body.GetPosition().y - 0.5f) < 0.05f, "let go, it falls to the floor again");
		}
		{   // The hand cannot take it through the floor, nor push the floor
			Box box(world, glm::vec3(0.5f), {}, { 5, 0.5f, 0 }, kStraight, 10.0f);
			BodyPull pull;
			pull.Take(bullet, *box.Body.GetRigidBody(), { 5, 1, 0 });
			pull.Target = { 5, -3, 0 };
			Steps(bullet, 120, &pull);
			Check(box.Body.GetPosition().y > 0.4f, "pulled into the floor, it stays on it");
			pull.Target = { 5, 1, 0 };
			Steps(bullet, 30, &pull);
			pull.Target = { 15, 6, 0 };
			Steps(bullet, 10, &pull);
			pull.Drop();
			Check(box.Body.GetLinearVelocity().x > 5.0f, "let go while it moves, it is thrown");
		}
		BodyPull pull;
		{
			Box box(world, glm::vec3(0.5f), {}, { -5, 0.5f, 0 }, kStraight, 10.0f);
			pull.Take(bullet, *box.Body.GetRigidBody(), { -5, 1, 0 });
			Steps(bullet, 2, &pull);
		}
		Check(!pull.Begin(bullet, 1.0f / 60.0f) && !pull.IsHolding(), "a body that is gone is dropped");
		Steps(bullet, 2);
	}

	void Carried() {
		PhysicsWorld world;
		auto& bullet = *world.GetDynamicsWorld();
		Box floor(world, { 20, 0.5f, 20 }, {}, { 0, -0.5f, 0 }, kStraight, 0.0f);
		Box moved(world, glm::vec3(0.5f), {}, { 0, 0.5f, 0 }, kStraight, 10.0f), other(world, glm::vec3(0.5f), {}, { 1.5f, 0.5f, 0 }, kStraight, 10.0f);
		Steps(bullet, 200);
		btRigidBody& body = *moved.Body.GetRigidBody();
		const btVector3 inertia = body.getLocalInertia();
		CarriedBody carried;
		carried.Take(bullet, body);
		// (with stepSimulation as the engine calls it: that is where Bullet finds the speed of what is carried)
		for (int i = 1; i <= 60; i++) {
			moved.Body.SetTransform({ i * 0.03f, 0.5f, 0 }, kStraight);
			world.StepSimulation(1.0f / 60.0f);
		}
		Check(Near(moved.Body.GetPosition(), { 1.8f, 0.5f, 0 }), "what is carried is exactly where it is put");
		Check(other.Body.GetPosition().x > 2.6f, "and pushes what it meets");
		moved.Body.SetTransform({ 1.8f, 3.0f, 0 }, kStraight);
		for (int i = 0; i < 30; i++) world.StepSimulation(1.0f / 60.0f);
		Check(Near(moved.Body.GetPosition(), { 1.8f, 3.0f, 0 }), "held up, it does not fall");
		carried.Release(bullet);
		Check(!moved.Body.IsKinematic() && !moved.Body.IsStatic() && std::abs(moved.Body.GetMass() - 10.0f) < 1e-3f && (body.getLocalInertia() - inertia).length() < 1e-4f,
			"let go, it is the body that it was");
		Check(moved.Body.GetLinearVelocity() == glm::vec3(0.0f), "still");
		for (int i = 0; i < 180; i++) world.StepSimulation(1.0f / 60.0f);
		Check(std::abs(moved.Body.GetPosition().y - 0.5f) < 0.1f || std::abs(moved.Body.GetPosition().y - 1.5f) < 0.1f, "and it falls");
		// The floor itself, up and back
		CarriedBody ground;
		ground.Take(bullet, *floor.Body.GetRigidBody());
		const float before = other.Body.GetPosition().y;
		for (int i = 1; i <= 60; i++) {
			floor.Body.SetTransform({ 0, -0.5f + i * 0.02f, 0 }, kStraight);
			world.StepSimulation(1.0f / 60.0f);
		}
		Check(other.Body.GetPosition().y > before + 1.0f, "a floor that is carried lifts what stands on it");
		ground.Release(bullet);
		for (int i = 0; i < 60; i++) world.StepSimulation(1.0f / 60.0f);
		Check(floor.Body.IsStatic() && !floor.Body.IsKinematic() && other.Body.GetPosition().y > before + 1.0f, "let go, it is a floor again");
	}

	int RunSuite() {
		SharedShape();
		WhichTriangle();
		Held();
		Carried();
		Static();
		Kinematic(); Platform();
		Dynamic();
		HitBoxes();
		Casts();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("Physics", &Suite_Physics::RunSuite);
