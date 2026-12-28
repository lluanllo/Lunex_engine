#pragma once

/**
 * @file PhysicsComponents.h
 * @brief 2D and 3D rigid bodies, colliders, character controller, cloth, joints and ragdolls.
 */

#include "Core/Core.h"
#include "Core/UUID.h"
#include "Physics/Ragdoll/RagdollLayout.h"
#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace Lunex {

	class Model;

	//physics
	struct Rigidbody2DComponent {
		enum class BodyType { Static = 0, Dynamic, Kinematic };
		BodyType Type = BodyType::Static;
		bool FixedRotation = false;

		// Storage for runtime
		void* RuntimeBody = nullptr;

		// See Rigidbody3DComponent::LastSynced*
		glm::vec2 LastSyncedTranslation = { 0.0f, 0.0f };
		float LastSyncedRotation = 0.0f;

		Rigidbody2DComponent() = default;
		Rigidbody2DComponent(const Rigidbody2DComponent&) = default;
	};

	struct BoxCollider2DComponent {
		glm::vec2 Offset = { 0.0f, 0.0f };
		glm::vec2 Size = { 0.5f, 0.5f };

		float Density = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.0f;
		float RestitutionThreshold = 0.5f;

		// Storage for runtime
		void* RuntimeFixture = nullptr;

		BoxCollider2DComponent() = default;
		BoxCollider2DComponent(const BoxCollider2DComponent&) = default;
	};

	struct CircleCollider2DComponent {
		glm::vec2 Offset = { 0.0f, 0.0f };
		float Radius = 0.5f;

		float Density = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.0f;
		float RestitutionThreshold = 0.5f;

		// Storage for runtime
		void* RuntimeFixture = nullptr;

		CircleCollider2DComponent() = default;
		CircleCollider2DComponent(const CircleCollider2DComponent&) = default;
	};

	// ========================================
	// 3D PHYSICS COMPONENTS (Bullet3)
	// ========================================

	struct Rigidbody3DComponent {
		enum class BodyType { Static = 0, Dynamic, Kinematic };
		BodyType Type = BodyType::Dynamic;
		
		// Physics properties
		float Mass = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.3f;
		float LinearDamping = 0.04f;
		float AngularDamping = 0.05f;
		
		// Constraints
		glm::vec3 LinearFactor = { 1.0f, 1.0f, 1.0f };  // Lock axes (0 = locked, 1 = free)
		glm::vec3 AngularFactor = { 1.0f, 1.0f, 1.0f }; // Lock rotation axes
		
		// How it moves when its body is made (m/s, radians per second; dynamic bodies)
		glm::vec3 StartVelocity{ 0.0f };
		glm::vec3 StartSpin{ 0.0f };

		// CCD (Continuous Collision Detection) for fast moving objects
		bool UseCCD = false;
		float CcdMotionThreshold = 0.0f;
		float CcdSweptSphereRadius = 0.0f;
		
		// Collision filtering
		bool IsTrigger = false;
		int Layer = 0;                  // PhysicsLayers: which ones it collides with is in the project settings
		
		// Runtime data (not serialized)
		void* RuntimeBody = nullptr;
		void* RuntimeCollider = nullptr;
		bool Launched = false;          // it already had its StartVelocity
		bool Replaced = false;          // other bodies stand for it (its pieces, once it broke): it gets no other

		// Transform last exchanged with the physics world. If the TransformComponent differs
		// at the start of a step, something else (a script, the gizmo) moved the entity and
		// the change is pushed into the physics body instead of being overwritten.
		glm::vec3 LastSyncedTranslation = { 0.0f, 0.0f, 0.0f };
		glm::vec3 LastSyncedRotation = { 0.0f, 0.0f, 0.0f };

		// The next step makes its body (just instantiated): what it is given now goes to StartVelocity
		bool WaitsForBody() const { return !RuntimeBody && !Replaced && !Launched && Type == BodyType::Dynamic; }

		Rigidbody3DComponent() = default;
		// A copy is another object, and makes its own body
		Rigidbody3DComponent(const Rigidbody3DComponent& o) : Rigidbody3DComponent() { *this = o; }
		Rigidbody3DComponent(Rigidbody3DComponent&&) = default;
		Rigidbody3DComponent& operator=(Rigidbody3DComponent&&) = default;
		Rigidbody3DComponent& operator=(const Rigidbody3DComponent& o) {
			Type = o.Type; Mass = o.Mass; Friction = o.Friction; Restitution = o.Restitution; LinearDamping = o.LinearDamping; AngularDamping = o.AngularDamping;
			LinearFactor = o.LinearFactor; AngularFactor = o.AngularFactor; StartVelocity = o.StartVelocity; StartSpin = o.StartSpin; UseCCD = o.UseCCD; CcdMotionThreshold = o.CcdMotionThreshold;
			CcdSweptSphereRadius = o.CcdSweptSphereRadius; IsTrigger = o.IsTrigger; Layer = o.Layer;
			return *this;   // (what is running here stays)
		}
	};

	struct BoxCollider3DComponent {
		glm::vec3 HalfExtents = { 0.5f, 0.5f, 0.5f };
		glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
		
		BoxCollider3DComponent() = default;
		BoxCollider3DComponent(const BoxCollider3DComponent&) = default;
	};

	struct SphereCollider3DComponent {
		float Radius = 0.5f;
		glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
		
		SphereCollider3DComponent() = default;
		SphereCollider3DComponent(const SphereCollider3DComponent&) = default;
	};

	struct CapsuleCollider3DComponent {
		float Radius = 0.5f;
		float Height = 2.0f;
		glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
		
		CapsuleCollider3DComponent() = default;
		CapsuleCollider3DComponent(const CapsuleCollider3DComponent&) = default;
	};

	struct MeshCollider3DComponent {
		enum class CollisionType { Convex, Concave };
		CollisionType Type = CollisionType::Convex;
		
		// For custom meshes
		std::vector<glm::vec3> Vertices;
		std::vector<uint32_t> Indices;
		
		// Will use entity's MeshComponent if available
		bool UseEntityMesh = true;
		
		MeshCollider3DComponent() = default;
		MeshCollider3DComponent(const MeshCollider3DComponent&) = default;
	};

	struct CylinderCollider3DComponent {
		glm::vec3 HalfExtents = { 0.5f, 0.5f, 0.5f }; // x=radius, y=halfHeight, z=radius
		glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
		
		CylinderCollider3DComponent() = default;
		CylinderCollider3DComponent(const CylinderCollider3DComponent&) = default;
	};

	struct ConeCollider3DComponent {
		float Radius = 0.5f;
		float Height = 1.0f;
		glm::vec3 Offset = { 0.0f, 0.0f, 0.0f };
		
		ConeCollider3DComponent() = default;
		ConeCollider3DComponent(const ConeCollider3DComponent&) = default;
	};

	struct CharacterController3DComponent {
		// Capsule shape for the character
		float Radius = 0.3f;
		float Height = 1.8f;
		
		// Movement properties
		float StepHeight = 0.35f;       // Max step the character can climb
		float MaxSlopeAngle = 45.0f;    // Max slope angle in degrees the character can walk
		float MoveSpeed = 5.0f;         // Default movement speed (m/s)
		float JumpForce = 5.0f;         // Initial jump velocity (m/s)
		float GravityScale = 1.0f;      // Multiplier for gravity
		
		// Ground detection
		float SkinWidth = 0.08f;        // Small offset to prevent getting stuck
		bool IsGrounded = false;        // Runtime: is the character on the ground
		float GroundAcceleration = 14.0f;   // how fast it reaches the speed asked for (1/s)
		float AirAcceleration = 2.5f;
		float PushMass = 70.0f;         // weight with which it pushes bodies and stands on them (kg)
		float CoyoteTime = 0.12f;       // seconds after leaving the ground when it may still jump
		int Layer = 0;                  // PhysicsLayers
		bool Floats = true;             // water holds it up with its head out; else it walks on the bottom
		float SwimSpeed = 0.6f;         // of the speed asked for, when the water carries it

		// In the water (runtime). InWater: how much of its height is; SwimInput: m/s up or down asked for this frame
		float InWater = 0.0f, SwimInput = 0.0f;
		bool Swimming = false;          // it does not touch the bottom
		glm::vec3 WaterVelocity{ 0.0f };

		// Runtime (CharacterSystem3D). MoveInput: horizontal velocity wanted this frame (m/s), JumpRequest: speed of a jump
		glm::vec3 MoveInput{ 0.0f };
		float JumpRequest = 0.0f;
		glm::vec3 Velocity{ 0.0f }, GroundNormal{ 0.0f, 1.0f, 0.0f }, GroundVelocity{ 0.0f }, LastSynced{ 0.0f };
		float SinceGround = 1000.0f, StandHeight = 0.0f;
		bool NetworkDriven = false;     // another player's: moved by the network, not stepped here
		const void* GroundObject = nullptr;   // btCollisionObject it stands on
		glm::vec3 GroundLocal{ 0.0f }, GroundPoint{ 0.0f };
		
		// Runtime data (not serialized)
		void* RuntimeController = nullptr;
		void* RuntimeGhostObject = nullptr;
		
		CharacterController3DComponent() = default;
		// (copies have their own capsule)
		CharacterController3DComponent(const CharacterController3DComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		CharacterController3DComponent(CharacterController3DComponent&&) = default;
		CharacterController3DComponent& operator=(CharacterController3DComponent&&) = default;
		CharacterController3DComponent& operator=(const CharacterController3DComponent& o) {
			Radius = o.Radius; Height = o.Height; StepHeight = o.StepHeight; MaxSlopeAngle = o.MaxSlopeAngle; MoveSpeed = o.MoveSpeed; JumpForce = o.JumpForce;
			GravityScale = o.GravityScale; SkinWidth = o.SkinWidth; GroundAcceleration = o.GroundAcceleration; AirAcceleration = o.AirAcceleration;
			PushMass = o.PushMass; CoyoteTime = o.CoyoteTime; Layer = o.Layer;
			Floats = o.Floats; SwimSpeed = o.SwimSpeed;
			IsGrounded = false;
			return *this;
		}
	};

	// ========================================================================
	// CLOTH
	// ========================================================================

	struct ClothRuntime;

	// Simulated cloth (ClothSystem). Generates its own grid or simulates the entity's mesh.
	struct ClothComponent {
		enum class PinMode { None = 0, TopEdge, TopCorners, LeftEdge, FourCorners, AllEdges, Group };

		// ---- Shape ----
		bool GenerateGrid = true;          // false: simulate the mesh of the Mesh component
		glm::vec2 Size{ 2.0f, 2.0f };
		int SegmentsX = 32, SegmentsY = 32;
		// ---- Pins ----
		PinMode Pins = PinMode::TopEdge;
		std::string PinGroup;              // Pins = Group (the entity's mesh only): weight 1 pinned, less held softly
		uint64_t PinTarget = 0;            // pinned points follow this entity (0 = this one)
		// ---- Material ----
		float Mass = 1.0f;                 // whole cloth, kg
		float StretchCompliance = 0.0f;    // 0 = does not stretch
		float BendCompliance = 0.0005f;    // higher = softer folds
		float Damping = 0.4f;
		float Thickness = 0.03f;
		float Friction = 0.4f;
		// ---- Forces ----
		float GravityScale = 1.0f;
		glm::vec3 Wind{ 0.0f };
		float WindTurbulence = 0.5f;
		float AirDrag = 0.6f;
		// ---- Collisions ----
		bool PushBodies = true;            // dynamic rigid bodies feel the cloth
		bool SelfCollision = false;
		// ---- Tearing ----
		bool Tearable = false;
		float TearStretch = 1.6f;          // edge length / rest length that breaks it
		// ---- Quality ----
		int Substeps = 10;

		std::shared_ptr<ClothRuntime> Runtime;   // not serialized, not copied
		Ref<Model> Preview;                      // edit mode grid
		glm::vec4 PreviewKey{ 0.0f };

		ClothComponent() = default;
		ClothComponent(const ClothComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		ClothComponent(ClothComponent&&) = default;
		ClothComponent& operator=(ClothComponent&&) = default;
		ClothComponent& operator=(const ClothComponent& o) {
			GenerateGrid = o.GenerateGrid; Size = o.Size; SegmentsX = o.SegmentsX; SegmentsY = o.SegmentsY; Pins = o.Pins; PinGroup = o.PinGroup; PinTarget = o.PinTarget;
			Mass = o.Mass; StretchCompliance = o.StretchCompliance; BendCompliance = o.BendCompliance; Damping = o.Damping; Thickness = o.Thickness;
			Friction = o.Friction; GravityScale = o.GravityScale; Wind = o.Wind; WindTurbulence = o.WindTurbulence; AirDrag = o.AirDrag;
			PushBodies = o.PushBodies; SelfCollision = o.SelfCollision; Tearable = o.Tearable; TearStretch = o.TearStretch; Substeps = o.Substeps;
			Runtime.reset();
			return *this;
		}
	};
#define LNX_CLOTH_FIELDS(F) F(GenerateGrid) F(Size) F(SegmentsX) F(SegmentsY) F(PinGroup) F(PinTarget) F(Mass) F(StretchCompliance) F(BendCompliance) F(Damping) F(Thickness) F(Friction) \
	F(GravityScale) F(Wind) F(WindTurbulence) F(AirDrag) F(PushBodies) F(SelfCollision) F(Tearable) F(TearStretch) F(Substeps)

	// ========================================================================
	// JOINT (physics constraint between two rigid bodies, optionally breakable)
	// ========================================================================

	struct JointComponent {
		enum class JointType { Fixed = 0, BallSocket, Hinge, Slider, Spring, Rope };
		JointType Type = JointType::Fixed;
		uint64_t ConnectedEntity = 0;             // 0 = the world
		glm::vec3 Anchor{ 0.0f };                 // local to this entity (unscaled)
		glm::vec3 Axis{ 0.0f, 1.0f, 0.0f };       // hinge / slider axis, local
		bool UseLimits = false;
		float LowerLimit = -45.0f;                // degrees (hinge, ball) or meters (slider)
		float UpperLimit = 45.0f;
		bool UseMotor = false;
		float MotorSpeed = 90.0f;                 // degrees/s or m/s
		float MotorForce = 10.0f;
		float Stiffness = 100.0f;                 // spring, N/m
		float SpringDamping = 2.0f;
		float RopeLength = 0.0f;                  // 0 = distance at start
		bool CollideConnected = false;
		bool Breakable = false;
		float BreakForce = 500.0f;                // newtons

		// Runtime (not serialized, not copied)
		void* Runtime = nullptr;                  // btTypedConstraint
		bool Broken = false;
		bool Created = false;
		bool BrokeThisFrame = false;
		bool BreakRequested = false;              // BreakJoint() from a script
		float RuntimeLength = 0.0f;
		glm::vec3 RuntimeAnchorB{ 0.0f };         // rope: anchor in the other body's space

		JointComponent() = default;
		JointComponent(const JointComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		JointComponent(JointComponent&&) = default;
		JointComponent& operator=(JointComponent&&) = default;
		JointComponent& operator=(const JointComponent& o) {
			Type = o.Type; ConnectedEntity = o.ConnectedEntity; Anchor = o.Anchor; Axis = o.Axis; UseLimits = o.UseLimits; LowerLimit = o.LowerLimit;
			UpperLimit = o.UpperLimit; UseMotor = o.UseMotor; MotorSpeed = o.MotorSpeed; MotorForce = o.MotorForce; Stiffness = o.Stiffness;
			SpringDamping = o.SpringDamping; RopeLength = o.RopeLength; CollideConnected = o.CollideConnected; Breakable = o.Breakable; BreakForce = o.BreakForce;
			Runtime = nullptr; Broken = o.Broken; Created = false; BrokeThisFrame = false; BreakRequested = false; RuntimeLength = 0.0f;
			return *this;
		}
	};
#define LNX_JOINT_FIELDS(F) F(ConnectedEntity) F(Anchor) F(Axis) F(UseLimits) F(LowerLimit) F(UpperLimit) F(UseMotor) F(MotorSpeed) F(MotorForce) F(Stiffness) \
	F(SpringDamping) F(RopeLength) F(CollideConnected) F(Breakable) F(BreakForce) F(Broken)

	// ========================================================================
	// RAGDOLL
	// ========================================================================

	struct RagdollRuntime;

	// The skeleton of the entity's skinned mesh as jointed capsules (RagdollSystem). At rest the animation
	// moves them, so rays and bodies hit the limbs; active, physics moves the skeleton. Needs an Animator.
	struct RagdollComponent {
		bool Active = false;               // physics moves the skeleton (scripts switch it while playing)
		float Mass = 70.0f;                // kg, shared by the parts by their volume
		float SwingLimit = 45.0f;          // degrees a joint bends from the pose it had when the ragdoll took over
		float TwistLimit = 20.0f;          // degrees a bone turns around itself
		float MinBoneLength = 0.04f;       // share of the height: shorter bones (fingers, toes) ride on their parent
		float Friction = 0.8f;
		float Restitution = 0.0f;
		float LinearDamping = 0.05f;
		float AngularDamping = 0.85f;
		float HingeRange = 70.0f;          // degrees a knee or an elbow bends past what the animation showed
		float BlendOut = 0.3f;             // seconds back to the animation when it turns off
		bool HitBoxes = true;              // at rest the limbs follow the animation as bodies (rays, pushes)
		bool FollowBody = true;            // active, the entity goes to the ground under the hips (it gets up there)
		std::vector<RagdollBone> Bones;    // the bones with a body (empty: chosen from the skeleton)

		std::shared_ptr<RagdollRuntime> Runtime;   // not serialized, not copied

		RagdollComponent() = default;
		RagdollComponent(const RagdollComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		RagdollComponent(RagdollComponent&&) = default;
		RagdollComponent& operator=(RagdollComponent&&) = default;
		RagdollComponent& operator=(const RagdollComponent& o) {
			Active = o.Active; Mass = o.Mass; SwingLimit = o.SwingLimit; TwistLimit = o.TwistLimit; MinBoneLength = o.MinBoneLength;
			Friction = o.Friction; Restitution = o.Restitution; LinearDamping = o.LinearDamping; AngularDamping = o.AngularDamping;
			HingeRange = o.HingeRange; BlendOut = o.BlendOut; HitBoxes = o.HitBoxes; FollowBody = o.FollowBody; Bones = o.Bones;
			Runtime.reset();
			return *this;
		}

		RagdollFit Fit() const {
			RagdollFit fit;
			fit.MinBoneLength = MinBoneLength;
			fit.SwingLimit = SwingLimit;
			fit.TwistLimit = TwistLimit;
			fit.Bones = Bones;
			return fit;
		}
	};
#define LNX_RAGDOLL_FIELDS(F) F(Active) F(Mass) F(SwingLimit) F(TwistLimit) F(MinBoneLength) F(Friction) F(Restitution) F(LinearDamping) F(AngularDamping) F(HingeRange) F(BlendOut) F(HitBoxes) F(FollowBody)

}
