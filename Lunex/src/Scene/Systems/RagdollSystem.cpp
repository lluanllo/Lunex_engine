#include "stpch.h"
#include "RagdollSystem.h"

#include "Physics/Physics.h"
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
		};

		RagdollLayout Layout;
		std::vector<Part> Parts;
		std::vector<std::unique_ptr<btConeTwistConstraint>> Joints;
		std::vector<const btCollisionObject*> Ignored;   // bodies of the entity and of those above it that the parts never meet
		btDiscreteDynamicsWorld* World = nullptr;
		bool InWorld = false;
		bool Simulating = false;
		float FollowStep = 0.0f;          // time between the last two poses followed
		int Followed = 0;
		std::vector<NodeTRS> LastPose;    // the pose physics gave in its last frame
		float BlendLeft = 0.0f;
		std::vector<std::pair<glm::vec3, glm::vec3>> Pending;   // pushes (point, impulse) asked for before physics took over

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
				if (in) World->addRigidBody(part.Body.get());
				else World->removeRigidBody(part.Body.get());
			}
		}

		void RemoveJoints() {
			const bool alive = WorldAlive();
			for (auto& joint : Joints) {
				if (alive) World->removeConstraint(joint.get());
				else {
					// (the cone twist only shows its bodies as const)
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

		// Physics takes over: dynamic bodies with the speed the animation gave them, joined around this pose
		void Start(RagdollRuntime& rt, const std::vector<entt::entity>& family) {
			rt.SetInWorld(true);
			btDiscreteDynamicsWorld* world = rt.World;
			const bool moving = rt.Followed >= 2 && rt.FollowStep > 1e-5f;
			for (auto& part : rt.Parts) {
				btRigidBody* body = part.Body.get();
				world->removeRigidBody(body);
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
				world->addRigidBody(body);
			}

			// (bodies of the family made since the ragdoll was built)
			IgnoreFamily(rt, family);

			// Joints at the head of every part, twisting around its axis
			for (size_t i = 0; i < rt.Parts.size(); i++) {
				const int parent = rt.Layout.Parts[i].Parent;
				if (parent < 0) continue;
				const glm::mat4 body = rt.BodyMatrix(i);
				const glm::vec3 joint = glm::vec3((body * rt.Parts[i].NodeFromBody)[3]);
				const glm::vec3 twist = glm::normalize(glm::vec3(body[1])), side = glm::normalize(glm::vec3(body[0]));
				const btTransform frame = Bt(joint, glm::normalize(glm::quat_cast(glm::mat3(twist, side, glm::cross(twist, side)))));
				btRigidBody& a = *rt.Parts[parent].Body;
				btRigidBody& b = *rt.Parts[i].Body;
				auto c = std::make_unique<btConeTwistConstraint>(a, b, a.getWorldTransform().inverse() * frame, b.getWorldTransform().inverse() * frame);
				const RagdollPart& p = rt.Layout.Parts[i];
				c->setLimit(p.Swing, p.Swing, p.Twist, 0.9f, 0.3f, 1.0f);
				world->addConstraint(c.get(), true);
				rt.Joints.push_back(std::move(c));
			}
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
		auto view = m_Context->Registry->view<RagdollComponent, MeshComponent, AnimatorComponent>();
		for (auto e : view) {
			auto& ragdoll = view.get<RagdollComponent>(e);
			auto& mesh = view.get<MeshComponent>(e);
			auto& animator = view.get<AnimatorComponent>(e);
			if (!mesh.MeshModel || !mesh.MeshModel->IsSkinned()) continue;
			const Skeleton& skeleton = *mesh.MeshModel->GetSkeleton();
			if (animator.Pose.size() != skeleton.Nodes.size()) continue;

			// The animated pose in the world
			const glm::mat4 world = scene->GetWorldTransform(Entity{ e, scene });
			AnimationSampler::NodeModelSpace(skeleton, animator.Pose, animated);
			for (auto& m : animated) m = world * m;

			const std::vector<entt::entity> family = Family(scene, e);
			if (!ragdoll.Runtime)
				ragdoll.Runtime = Build(e, ragdoll, skeleton, *mesh.MeshModel, animated, animator.BoneMatrices, world, *physics->GetDynamicsWorld(), family);
			RagdollRuntime& rt = *ragdoll.Runtime;
			if (rt.Parts.empty()) continue;

			if (ragdoll.Active && !rt.Simulating) Start(rt, family);
			else if (!ragdoll.Active && rt.Simulating) Stop(rt, ragdoll);

			if (!rt.Simulating) {
				rt.Pending.clear();
				Follow(rt, animated, dt, ragdoll.HitBoxes);
				if (rt.BlendLeft <= 0.0f || rt.LastPose.size() != animator.Pose.size()) continue;
				rt.BlendLeft -= dt;
				float w = 1.0f - std::clamp(rt.BlendLeft / std::max(ragdoll.BlendOut, 1e-4f), 0.0f, 1.0f);
				w = w * w * (3.0f - 2.0f * w);
				AnimationSampler::BlendPoses(rt.LastPose, animator.Pose, w, animator.Pose);
			}
			else {
				PoseFromBodies(rt, skeleton, world, animator.Pose);
				rt.LastPose = animator.Pose;
			}
			AnimationSampler::ComputePalette(skeleton, animator.Pose, animator.BoneMatrices,
				animator.ShowSkeleton ? &animator.NodeTransforms : nullptr);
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

	bool RagdollSystem::RootPosition(const RagdollComponent& ragdoll, glm::vec3& out) {
		if (!ragdoll.Runtime || ragdoll.Runtime->Parts.empty()) return false;
		out = Glm(ragdoll.Runtime->Parts[0].Body->getWorldTransform().getOrigin());
		return true;
	}

}
