#include "stpch.h"
#include "RagdollSystem.h"

#include "Physics/Physics.h"
#include "Physics/PhysicsLayers.h"
#include "Physics/Ragdoll/RagdollLayout.h"
#include "Resources/Animation/Animation.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

namespace Lunex {

	namespace {
		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		btTransform Bt(const glm::vec3& p, const glm::quat& q) { return btTransform(btQuaternion(q.x, q.y, q.z, q.w), Bt(p)); }
		glm::mat4 Glm(const btTransform& t) {
			const btQuaternion q = t.getRotation();
			return glm::translate(glm::mat4(1.0f), Glm(t.getOrigin())) * glm::mat4_cast(glm::quat(q.w(), q.x(), q.y(), q.z()));
		}
		glm::mat4 Matrix(const glm::vec3& p, const glm::quat& q) { return glm::translate(glm::mat4(1.0f), p) * glm::mat4_cast(q); }
		glm::mat4 Matrix(const NodeTRS& n) {
			return glm::translate(glm::mat4(1.0f), n.Translation) * glm::mat4_cast(n.Rotation) * glm::scale(glm::mat4(1.0f), n.Scale);
		}
		// The position and rotation of a transform that may be scaled
		void Rigid(const glm::mat4& m, glm::vec3& p, glm::quat& q) {
			p = glm::vec3(m[3]);
			glm::vec3 x = glm::vec3(m[0]), y = glm::vec3(m[1]);
			x = glm::normalize(x);
			y = glm::normalize(y - x * glm::dot(x, y));
			q = glm::normalize(glm::quat_cast(glm::mat3(x, y, glm::cross(x, y))));
		}
		// Any direction square to d
		glm::vec3 Square(const glm::vec3& d) {
			const glm::vec3 a = std::abs(d.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
			return glm::normalize(glm::cross(d, a));
		}
		// The axis of a capsule (its Y)
		glm::vec3 Up(const glm::quat& q) { return q * glm::vec3(0.0f, 1.0f, 0.0f); }
		// How much a part is bent on its parent around `axis` (0: in line, positive: turned around the axis)
		float BendAngle(const glm::vec3& parentDir, const glm::vec3& childDir, const glm::vec3& axis) {
			return std::atan2(glm::dot(glm::cross(parentDir, childDir), axis), glm::dot(parentDir, childDir));
		}
	}

	// ========================================================================
	// RUNTIME
	// ========================================================================

	struct RagdollRuntime {
		struct Part {
			std::unique_ptr<btCapsuleShape> Shape;
			std::unique_ptr<btRigidBody> Body;
			float Mass = 1.0f;
			btVector3 Inertia{ 0.0f, 0.0f, 0.0f };
			glm::mat4 NodeFromBody{ 1.0f };   // the node in the space of the body (keeps the scale of the entity)
			glm::mat4 BodyFromNode{ 1.0f };
			glm::vec3 Position[2]{};          // where the animation put it this frame and the one before
			glm::quat Rotation[2]{};
			// What the animation showed of its joint (knees and elbows always bend around one axis, one way)
			glm::vec3 BendSum{ 0.0f };        // bend axes in the space of the parent, weighted by how much they bend
			float BendWeight = 0.0f;
			int BendFrames = 0;
			float BendMin = 1e9f, BendMax = -1e9f;   // radians around the axis learned so far

			bool BendsOneWay() const { return BendFrames >= 8 && BendWeight > 0.0f && glm::length(BendSum) > 0.85f * BendWeight; }
		};

		RagdollLayout Layout;
		std::vector<Part> Parts;
		std::vector<std::unique_ptr<btTypedConstraint>> Joints;
		std::vector<const btCollisionObject*> Ignored;   // bodies of the entity and of those above it that the parts never meet
		btDiscreteDynamicsWorld* World = nullptr;
		int Layer = 0;                    // PhysicsLayers: of the entity, or of the character above it
		bool InWorld = false;
		bool Simulating = false;
		float FollowStep = 0.0f;          // time between the last two poses followed
		int Followed = 0;
		std::vector<NodeTRS> LastPose;    // the pose physics gave in its last frame
		float BlendLeft = 0.0f;
		std::vector<std::pair<glm::vec3, glm::vec3>> Pending;   // pushes (point, impulse) asked for before physics took over
		// Following the body: the entity keeps its place to the side of the hips and its height over the ground
		glm::vec3 BodyOffset{ 0.0f };
		std::optional<float> GroundGap;   // height of the entity over the ground under the hips (none: no ground)
		float HipsGap = 0.0f;             // height of the entity over the hips

		~RagdollRuntime() {
			RemoveJoints();
			SetInWorld(false);
		}

		// (the physics world may be gone already: it is shut down before the ragdolls when the scene stops)
		bool WorldAlive() const {
			PhysicsWorld* w = PhysicsCore::Get().GetWorld();
			return World && w && w->GetDynamicsWorld() == World;
		}

		void SetInWorld(bool in) {
			if (in == InWorld) return;
			InWorld = in;
			if (!WorldAlive()) return;
			for (auto& part : Parts) {
				BodyOwner::SetHitBox(*part.Body, !Simulating);
				if (in) PhysicsLayers::Add(*World, *part.Body, Layer);
				else World->removeRigidBody(part.Body.get());
			}
		}

		void RemoveJoints() {
			const bool alive = WorldAlive();
			for (auto& joint : Joints) {
				if (alive) World->removeConstraint(joint.get());
				else {
					btTypedConstraint& c = *joint;
					c.getRigidBodyA().removeConstraintRef(&c);
					c.getRigidBodyB().removeConstraintRef(&c);
				}
			}
			Joints.clear();
		}

		glm::mat4 BodyMatrix(size_t i) const { return Glm(Parts[i].Body->getWorldTransform()); }
	};

	namespace {

		// The impulse goes to the part whose capsule is nearest to the point
		void ApplyPush(RagdollRuntime& rt, const glm::vec3& point, const glm::vec3& impulse) {
			btRigidBody* nearest = nullptr;
			float best = 1e30f;
			for (auto& part : rt.Parts) {
				const btTransform& t = part.Body->getWorldTransform();
				const glm::vec3 center = Glm(t.getOrigin()), axis = Glm(t.getBasis().getColumn(1));
				const float half = part.Shape->getHalfHeight();
				const float along = std::clamp(glm::dot(point - center, axis), -half, half);
				const float d = glm::distance(point, center + axis * along) - part.Shape->getRadius();
				if (d < best) { best = d; nearest = part.Body.get(); }
			}
			if (!nearest) return;
			nearest->activate(true);
			nearest->applyImpulse(Bt(impulse), Bt(point) - nearest->getCenterOfMassPosition());
		}

		// The entity and those above it: their bodies (a character capsule on the parent) never meet the parts
		std::vector<entt::entity> Family(Scene* scene, entt::entity e) {
			std::vector<entt::entity> family;
			for (Entity x{ e, scene }; x && family.size() < 64; x = scene->GetParent(x)) family.push_back(x);
			return family;
		}

		// The parts and the bodies of the family ignore each other (also in the queries of a character:
		// they ask checkCollideWith)
		void IgnoreFamily(RagdollRuntime& rt, const std::vector<entt::entity>& family) {
			const auto& objects = rt.World->getCollisionObjectArray();
			for (int k = 0; k < objects.size(); k++) {
				const btCollisionObject* o = objects[k];
				if (std::find(family.begin(), family.end(), BodyOwner::Of(o)) == family.end()) continue;
				if (std::find(rt.Ignored.begin(), rt.Ignored.end(), o) != rt.Ignored.end()) continue;
				if (std::any_of(rt.Parts.begin(), rt.Parts.end(), [o](const auto& p) { return p.Body.get() == o; })) continue;
				for (auto& part : rt.Parts) part.Body->setIgnoreCollisionCheck(o, true);
				rt.Ignored.push_back(o);
			}
		}

		std::shared_ptr<RagdollRuntime> Build(entt::entity e, const RagdollComponent& ragdoll, const Skeleton& skeleton, const Model& model,
			const std::vector<glm::mat4>& animated, const std::vector<glm::mat4>& palette, const glm::mat4& world, btDiscreteDynamicsWorld& physics,
			const std::vector<entt::entity>& family)
		{
			auto rt = std::make_shared<RagdollRuntime>();
			rt->World = &physics;
			rt->Layout = Ragdoll::Fit(skeleton, animated, &model, palette, world, ragdoll.Fit());
			if (rt->Layout.Parts.empty()) {
				LNX_LOG_WARN("Ragdoll: the skeleton has no bone to give a body");
				return rt;
			}

			float volume = 0.0f;
			for (const auto& p : rt->Layout.Parts) volume += p.Volume();
			for (const RagdollPart& p : rt->Layout.Parts) {
				const float len = p.Length();
				const glm::vec3 dir = len > 1e-6f ? (p.B - p.A) / len : glm::vec3(0.0f, 1.0f, 0.0f);
				// The capsule's own axis is Y; its X follows the bone, so that the roll of the body is the bone's
				glm::vec3 x = glm::vec3(animated[p.Node][0]);
				x -= dir * glm::dot(x, dir);
				x = glm::dot(x, x) > 1e-10f ? glm::normalize(x) : Square(dir);
				const glm::quat q = glm::normalize(glm::quat_cast(glm::mat3(x, dir, glm::cross(x, dir))));
				const glm::vec3 center = (p.A + p.B) * 0.5f;

				RagdollRuntime::Part part;
				part.Shape = std::make_unique<btCapsuleShape>(p.Radius, std::max(len - 2.0f * p.Radius, 1e-3f));
				part.Mass = std::max(ragdoll.Mass * p.Volume() / std::max(volume, 1e-9f), 0.05f);
				part.Shape->calculateLocalInertia(part.Mass, part.Inertia);

				btRigidBody::btRigidBodyConstructionInfo info(0.0f, nullptr, part.Shape.get());
				info.m_startWorldTransform = Bt(center, q);
				info.m_friction = ragdoll.Friction;
				info.m_rollingFriction = 0.02f;
				info.m_restitution = ragdoll.Restitution;
				info.m_linearDamping = std::clamp(ragdoll.LinearDamping, 0.0f, 1.0f);
				info.m_angularDamping = std::clamp(ragdoll.AngularDamping, 0.0f, 1.0f);
				info.m_linearSleepingThreshold = 0.3f;
				info.m_angularSleepingThreshold = 0.5f;
				part.Body = std::make_unique<btRigidBody>(info);
				part.Body->setCollisionFlags(part.Body->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
				part.Body->setActivationState(DISABLE_DEACTIVATION);
				// Thin and fast limbs would go through the floor in one step
				part.Body->setCcdMotionThreshold(p.Radius * 0.5f);
				part.Body->setCcdSweptSphereRadius(p.Radius * 0.8f);
				BodyOwner::Set(*part.Body, e);

				part.NodeFromBody = glm::inverse(Matrix(center, q)) * animated[p.Node];
				part.BodyFromNode = glm::inverse(part.NodeFromBody);
				part.Position[0] = part.Position[1] = center;
				part.Rotation[0] = part.Rotation[1] = q;
				rt->Parts.push_back(std::move(part));
			}
			for (const auto& [i, j] : rt->Layout.Overlaps) rt->Parts[i].Body->setIgnoreCollisionCheck(rt->Parts[j].Body.get(), true);
			IgnoreFamily(*rt, family);
			return rt;
		}

		// At rest: the parts go where the animation puts the bones
		void Follow(RagdollRuntime& rt, const std::vector<glm::mat4>& animated, float dt, bool hitBoxes) {
			rt.SetInWorld(hitBoxes);
			for (size_t i = 0; i < rt.Parts.size(); i++) {
				auto& part = rt.Parts[i];
				part.Position[1] = part.Position[0];
				part.Rotation[1] = part.Rotation[0];
				Rigid(animated[rt.Layout.Parts[i].Node] * part.BodyFromNode, part.Position[0], part.Rotation[0]);
				part.Body->setWorldTransform(Bt(part.Position[0], part.Rotation[0]));
			}
			rt.FollowStep = dt;
			rt.Followed++;
		}

		// Learns from the pose followed how every joint bends
		void LearnBends(RagdollRuntime& rt) {
			const float least = std::sin(glm::radians(8.0f));
			for (size_t i = 0; i < rt.Parts.size(); i++) {
				const int parent = rt.Layout.Parts[i].Parent;
				if (parent < 0) continue;
				auto& part = rt.Parts[i];
				const glm::quat& qp = rt.Parts[parent].Rotation[0];
				const glm::vec3 dp = Up(qp), dc = Up(part.Rotation[0]), bend = glm::cross(dp, dc);
				const float amount = glm::length(bend);
				if (amount > least) {
					part.BendSum += glm::inverse(qp) * bend;
					part.BendWeight += amount;
					part.BendFrames++;
				}
				if (glm::dot(part.BendSum, part.BendSum) > 1e-12f) {
					const float angle = BendAngle(dp, dc, qp * glm::normalize(part.BendSum));
					part.BendMin = std::min(part.BendMin, angle);
					part.BendMax = std::max(part.BendMax, angle);
				}
			}
		}

		// The height of the ground under a point (what is not the entity or above it)
		std::optional<float> GroundBelow(const RagdollRuntime& rt, const std::vector<entt::entity>& family, const glm::vec3& from) {
			struct Ray : btCollisionWorld::ClosestRayResultCallback {
				const std::vector<entt::entity>* Family = nullptr;
				Ray(const btVector3& a, const btVector3& b) : ClosestRayResultCallback(a, b) { m_collisionFilterGroup = btBroadphaseProxy::AllFilter; }
				bool needsCollision(btBroadphaseProxy* proxy) const override {
					auto* o = static_cast<btCollisionObject*>(proxy->m_clientObject);
					return o->hasContactResponse() && std::find(Family->begin(), Family->end(), BodyOwner::Of(o)) == Family->end() &&
						ClosestRayResultCallback::needsCollision(proxy);
				}
			} ray(Bt(from), Bt(from - glm::vec3(0.0f, 100.0f, 0.0f)));
			ray.Family = &family;
			rt.World->rayTest(ray.m_rayFromWorld, ray.m_rayToWorld, ray);
			if (!ray.hasHit()) return std::nullopt;
			return ray.m_hitPointWorld.y();
		}

		glm::vec3 Hips(const RagdollRuntime& rt) { return Glm(rt.Parts[0].Body->getWorldTransform().getOrigin()); }

		// Where the entity goes while the body lies: beside the hips as it was, its height over the ground
		glm::vec3 EntityPlace(const RagdollRuntime& rt, const std::vector<entt::entity>& family) {
			const glm::vec3 hips = Hips(rt);
			const std::optional<float> ground = rt.GroundGap ? GroundBelow(rt, family, hips) : std::nullopt;
			const float y = ground ? *ground + *rt.GroundGap : hips.y + rt.HipsGap;
			return glm::vec3(hips.x + rt.BodyOffset.x, y, hips.z + rt.BodyOffset.z);
		}

		// The joint of a part with its parent, made around the pose they have now. A part that the animation
		// always bent one way (knee, elbow) gets a hinge from straight to a little past the most it bent;
		// the rest a cone with twist
		std::unique_ptr<btTypedConstraint> MakeJoint(RagdollRuntime& rt, size_t i, const RagdollComponent& ragdoll) {
			const RagdollPart& p = rt.Layout.Parts[i];
			auto& part = rt.Parts[i];
			btRigidBody& a = *rt.Parts[p.Parent].Body;
			btRigidBody& b = *part.Body;
			const glm::mat4 body = rt.BodyMatrix(i);
			const glm::vec3 joint = glm::vec3((body * part.NodeFromBody)[3]);
			const btQuaternion ra = a.getWorldTransform().getRotation();
			const glm::quat qp(ra.w(), ra.x(), ra.y(), ra.z());
			const glm::vec3 dp = Up(qp), dc = glm::normalize(glm::vec3(body[1]));

			const bool hinge = p.Joint == RagdollJoint::Hinge || (p.Joint == RagdollJoint::Auto && part.BendsOneWay());
			if (!hinge) {
				const glm::vec3 side = glm::normalize(glm::vec3(body[0]));
				const btTransform frame = Bt(joint, glm::normalize(glm::quat_cast(glm::mat3(dc, side, glm::cross(dc, side)))));
				auto c = std::make_unique<btConeTwistConstraint>(a, b, a.getWorldTransform().inverse() * frame, b.getWorldTransform().inverse() * frame);
				c->setLimit(p.Swing, p.Swing, p.Twist, 0.9f, 0.3f, 1.0f);
				return c;
			}

			// The axis it bent around (or, never seen bending, the one it bends around now, or its parent's side)
			glm::vec3 axis;
			if (glm::dot(part.BendSum, part.BendSum) > 1e-12f) axis = qp * glm::normalize(part.BendSum);
			else {
				const glm::vec3 bend = glm::cross(dp, dc);
				axis = glm::length(bend) > std::sin(glm::radians(5.0f)) ? glm::normalize(bend) : qp * glm::vec3(1.0f, 0.0f, 0.0f);
			}
			axis -= dc * glm::dot(axis, dc);
			axis = glm::dot(axis, axis) > 1e-10f ? glm::normalize(axis) : Square(dc);

			const float now = BendAngle(dp, dc, axis);
			const float seenMin = std::min(part.BendMin, now), seenMax = std::max(part.BendMax, now);
			// A limb that straightens does not go past straight; the other side opens as far as the range
			const float low = seenMin < glm::radians(20.0f) ? std::min(glm::radians(-5.0f), seenMin) : seenMin - glm::radians(20.0f);
			const float high = std::max(std::min(seenMax + glm::radians(std::clamp(ragdoll.HingeRange, 0.0f, 170.0f)), glm::radians(160.0f)), seenMax);

			// Bullet's hinge angle grows as the second body turns around -Z: with Z against the axis, bending more is a larger angle
			const glm::vec3 z = -axis, x = glm::normalize(dc - z * glm::dot(dc, z)), y = glm::cross(z, x);
			const btTransform frame = Bt(joint, glm::normalize(glm::quat_cast(glm::mat3(x, y, z))));
			auto h = std::make_unique<btHingeConstraint>(a, b, a.getWorldTransform().inverse() * frame, b.getWorldTransform().inverse() * frame);
			h->setLimit(low - now, high - now, 0.9f, 0.3f, 1.0f);
			return h;
		}

		// Physics takes over: dynamic bodies with the speed the animation gave them, joined around this pose
		void Start(RagdollRuntime& rt, const RagdollComponent& ragdoll, const std::vector<entt::entity>& family, const glm::vec3& entityPosition) {
			rt.SetInWorld(true);
			btDiscreteDynamicsWorld* world = rt.World;
			const bool moving = rt.Followed >= 2 && rt.FollowStep > 1e-5f;
			for (auto& part : rt.Parts) {
				btRigidBody* body = part.Body.get();
				world->removeRigidBody(body);
				BodyOwner::SetHitBox(*body, false);
				body->setCollisionFlags(body->getCollisionFlags() & ~btCollisionObject::CF_KINEMATIC_OBJECT);
				body->setMassProps(part.Mass, part.Inertia);
				body->updateInertiaTensor();
				glm::vec3 linear(0.0f), angular(0.0f);
				if (moving) {
					linear = (part.Position[0] - part.Position[1]) / rt.FollowStep;
					glm::quat turn = part.Rotation[0] * glm::inverse(part.Rotation[1]);
					if (turn.w < 0.0f) turn = -turn;
					const float half = std::acos(std::clamp(turn.w, -1.0f, 1.0f)), s = std::sin(half);
					if (s > 1e-5f) angular = glm::vec3(turn.x, turn.y, turn.z) / s * (2.0f * half / rt.FollowStep);
					// (a jump of the animation, a teleport, is not a speed)
					if (glm::length(linear) > 30.0f || glm::length(angular) > 60.0f) linear = angular = glm::vec3(0.0f);
				}
				body->setLinearVelocity(Bt(linear));
				body->setAngularVelocity(Bt(angular));
				body->forceActivationState(ACTIVE_TAG);
				body->setDeactivationTime(0.0f);
				PhysicsLayers::Add(*world, *body, rt.Layer);
			}

			// (bodies of the family made since the ragdoll was built)
			IgnoreFamily(rt, family);

			// Joints at the head of every part
			for (size_t i = 0; i < rt.Parts.size(); i++) {
				if (rt.Layout.Parts[i].Parent < 0) continue;
				auto c = MakeJoint(rt, i, ragdoll);
				world->addConstraint(c.get(), true);
				rt.Joints.push_back(std::move(c));
			}

			// Where the entity stands to the body, to keep it there while the body lies
			const glm::vec3 hips = Hips(rt);
			rt.BodyOffset = glm::vec3(entityPosition.x - hips.x, 0.0f, entityPosition.z - hips.z);
			rt.HipsGap = entityPosition.y - hips.y;
			const std::optional<float> ground = GroundBelow(rt, family, hips);
			rt.GroundGap = ground ? std::optional<float>(entityPosition.y - *ground) : std::nullopt;
			rt.Simulating = true;
			rt.BlendLeft = 0.0f;
			for (const auto& [point, impulse] : rt.Pending) ApplyPush(rt, point, impulse);
			rt.Pending.clear();
		}

		// Back to the animation: kinematic again, fading from the last pose physics gave
		void Stop(RagdollRuntime& rt, const RagdollComponent& ragdoll) {
			rt.RemoveJoints();
			rt.SetInWorld(false);
			for (auto& part : rt.Parts) {
				btRigidBody* body = part.Body.get();
				body->setCollisionFlags(body->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
				body->setMassProps(0.0f, btVector3(0.0f, 0.0f, 0.0f));
				body->updateInertiaTensor();
				body->setLinearVelocity(btVector3(0.0f, 0.0f, 0.0f));
				body->setAngularVelocity(btVector3(0.0f, 0.0f, 0.0f));
				body->forceActivationState(DISABLE_DEACTIVATION);
			}
			rt.Simulating = false;
			rt.Followed = 0;
			rt.BlendLeft = ragdoll.BlendOut;
		}

		// The pose the bodies give: the parts where physics put them, the bones riding on them as animated
		void PoseFromBodies(const RagdollRuntime& rt, const Skeleton& skeleton, const glm::mat4& world, std::vector<NodeTRS>& pose) {
			const glm::mat4 toModel = glm::inverse(world);
			std::vector<glm::mat4> model(skeleton.Nodes.size());
			for (size_t i = 0; i < model.size(); i++) {
				const int part = rt.Layout.PartOfNode[i], parent = skeleton.Nodes[i].Parent;
				if (part >= 0) model[i] = toModel * rt.BodyMatrix(part) * rt.Parts[part].NodeFromBody;
				else model[i] = (parent >= 0 ? model[parent] : skeleton.GlobalInverse) * Matrix(pose[i]);
			}
			AnimationSampler::LocalFromModelSpace(skeleton, model, pose);
		}

	}

	// ========================================================================
	// SYSTEM
	// ========================================================================

	void RagdollSystem::OnRuntimeStop() {
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<RagdollComponent>()) m_Context->Registry->get<RagdollComponent>(e).Runtime.reset();
	}

	void RagdollSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !m_Context->OwningScene) return;
		PhysicsWorld* physics = PhysicsCore::Get().GetWorld();
		if (!physics || !physics->GetDynamicsWorld()) return;
		Scene* scene = m_Context->OwningScene;
		const float dt = static_cast<float>(ts);

		std::vector<glm::mat4> animated;
		std::chrono::steady_clock::duration building{};
		auto view = m_Context->Registry->view<RagdollComponent, MeshComponent, AnimatorComponent>();
		for (auto e : view) {
			auto& ragdoll = view.get<RagdollComponent>(e);
			auto& mesh = view.get<MeshComponent>(e);
			auto& animator = view.get<AnimatorComponent>(e);
			if (!mesh.MeshModel || !mesh.MeshModel->IsSkinned()) continue;
			const Skeleton& skeleton = *mesh.MeshModel->GetSkeleton();
			if (animator.Pose.size() != skeleton.Nodes.size()) continue;

			// The animated pose in the world
			glm::mat4 world = scene->GetWorldTransform(Entity{ e, scene });
			AnimationSampler::NodeModelSpace(skeleton, animator.Pose, animated);
			for (auto& m : animated) m = world * m;

			const std::vector<entt::entity> family = Family(scene, e);
			if (!ragdoll.Runtime) {
				// Many at once (a scene that starts, a wave of enemies): some every frame. One that has to fall cannot wait
				const auto now = std::chrono::steady_clock::now();
				if (!ragdoll.Active && building > std::chrono::milliseconds(4)) continue;
				// (its shapes are taken from the whole body, with the bones that are not drawn)
				std::vector<glm::mat4> whole;
				if (!animator.HiddenBones.empty()) AnimationSampler::ComputePalette(skeleton, animator.Pose, whole);
				ragdoll.Runtime = Build(e, ragdoll, skeleton, *mesh.MeshModel, animated, whole.empty() ? animator.BoneMatrices : whole, world, *physics->GetDynamicsWorld(), family);
				building += std::chrono::steady_clock::now() - now;
			}
			ragdoll.Runtime->Layer = PhysicsLayers::Of(Entity{ e, scene });
			RagdollRuntime& rt = *ragdoll.Runtime;
			if (rt.Parts.empty()) continue;

			if (ragdoll.Active && !rt.Simulating) Start(rt, ragdoll, family, glm::vec3(world[3]));
			else if (!ragdoll.Active && rt.Simulating) Stop(rt, ragdoll);

			if (!rt.Simulating) {
				rt.Pending.clear();
				Follow(rt, animated, dt, ragdoll.HitBoxes);
				LearnBends(rt);
				if (rt.BlendLeft <= 0.0f || rt.LastPose.size() != animator.Pose.size()) continue;
				rt.BlendLeft -= dt;
				float w = 1.0f - std::clamp(rt.BlendLeft / std::max(ragdoll.BlendOut, 1e-4f), 0.0f, 1.0f);
				w = w * w * (3.0f - 2.0f * w);
				AnimationSampler::BlendPoses(rt.LastPose, animator.Pose, w, animator.Pose);
			}
			else {
				// The entity (through the top of its hierarchy) goes with the body
				if (ragdoll.FollowBody) {
					const glm::vec3 move = EntityPlace(rt, family) - glm::vec3(world[3]);
					Entity top{ family.back(), scene };
					if (glm::dot(move, move) > 1e-10f && top.HasComponent<TransformComponent>()) {
						top.GetComponent<TransformComponent>().Translation += move;
						world = scene->GetWorldTransform(Entity{ e, scene });
					}
				}
				PoseFromBodies(rt, skeleton, world, animator.Pose);
				rt.LastPose = animator.Pose;
			}
			AnimationSampler::ComputePalette(skeleton, animator.Pose, animator.BoneMatrices, &animator.NodeTransforms);
			if (!animator.HiddenBones.empty()) AnimationSampler::HideNodes(skeleton, animator.HiddenBones, animator.NodeTransforms, animator.BoneMatrices);
		}
	}

	bool RagdollSystem::Push(RagdollComponent& ragdoll, const glm::vec3& point, const glm::vec3& impulse) {
		if (!ragdoll.Runtime || ragdoll.Runtime->Parts.empty()) return false;
		RagdollRuntime& rt = *ragdoll.Runtime;
		if (rt.Simulating) ApplyPush(rt, point, impulse);
		// Turned on this frame (by a script, before the ragdolls update): it waits for the bodies
		else if (ragdoll.Active) rt.Pending.emplace_back(point, impulse);
		else return false;
		return true;
	}

	std::string RagdollSystem::BoneOf(Entity entity, const btCollisionObject* body) {
		if (!entity || !body || !entity.HasComponent<RagdollComponent>() || !entity.HasComponent<MeshComponent>()) return {};
		const auto& runtime = entity.GetComponent<RagdollComponent>().Runtime;
		const auto& model = entity.GetComponent<MeshComponent>().MeshModel;
		if (!runtime || !model || !model->GetSkeleton()) return {};
		for (size_t i = 0; i < runtime->Parts.size(); i++) {
			if (runtime->Parts[i].Body.get() != body) continue;
			const size_t node = static_cast<size_t>(runtime->Layout.Parts[i].Node);
			return node < model->GetSkeleton()->Nodes.size() ? model->GetSkeleton()->Nodes[node].Name : std::string();
		}
		return {};
	}

	bool RagdollSystem::RootPosition(const RagdollComponent& ragdoll, glm::vec3& out) {
		if (!ragdoll.Runtime || ragdoll.Runtime->Parts.empty()) return false;
		out = Hips(*ragdoll.Runtime);
		return true;
	}

}
