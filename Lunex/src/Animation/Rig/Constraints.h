#pragma once

/**
 * @file Constraints.h
 * @brief Bone constraints like Blender's: Copy Location / Rotation / Scale / Transforms,
 * Limit Location / Rotation / Scale / Distance, Damped Track, Locked Track, Track To,
 * Stretch To, Child Of, Transformation, Maintain Volume, Floor and Inverse Kinematics, each
 * with owner and target spaces (world, pose, local with parent, local, owner-oriented local)
 * and influence. They are evaluated in the order Blender does, blending each result with
 * the matrix before it by its influence.
 *
 * Targets are bones of the same armature or any object given as a world matrix.
 */

#include "Armature.h"
#include "Pose.h"

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Lunex::Anim {

	enum class ConstraintType : uint8_t {
		CopyLocation, CopyRotation, CopyScale, CopyTransforms,
		LimitLocation, LimitRotation, LimitScale, LimitDistance,
		DampedTrack, LockedTrack, TrackTo, StretchTo,
		ChildOf, Transformation, MaintainVolume, Floor,
		IK
	};

	enum class ConstraintSpace : uint8_t { World, Pose, LocalWithParent, Local, LocalOwnerOrient, Custom };

	// Axis selector used by tracking constraints: X, Y, Z, -X, -Y, -Z
	enum class TrackAxis : uint8_t { X, Y, Z, NegX, NegY, NegZ };

	struct ConstraintTarget {
		// A bone of the same armature (BoneName) or, when External is set, any object whose
		// world matrix the resolver returns (and optionally one of its bones)
		bool External = false;
		uint64_t Entity = 0;
		std::string BoneName;
		int Bone = -1;               // resolved index for same-armature bones
		float HeadTail = 0.0f;       // 0 = head, 1 = tail
		bool Valid() const { return External || Bone >= 0; }
	};

	struct Constraint {
		ConstraintType Type = ConstraintType::CopyLocation;
		std::string Name;
		bool Enabled = true;
		float Influence = 1.0f;
		ConstraintSpace OwnerSpace = ConstraintSpace::World;
		ConstraintSpace TargetSpace = ConstraintSpace::World;
		ConstraintTarget Target;
		ConstraintTarget PoleTarget;          // IK
		// Result stays in the owner space instead of going back to world (Blender sets this on
		// Child Of added to bones, whose owner space is then Pose)
		bool SpaceOnce = false;

		// Axes and inversion (Copy Location/Rotation/Scale)
		bool UseX = true, UseY = true, UseZ = true;
		bool InvertX = false, InvertY = false, InvertZ = false;
		bool UseOffset = false;

		// Copy Rotation / Copy Transforms / Transformation mixing
		enum class Mix : uint8_t { Replace, Add, Before, After, Offset, BeforeFull, AfterFull, BeforeSplit, AfterSplit, Multiply };
		Mix MixMode = Mix::Replace;
		RotationMode EulerOrder = RotationMode::Quaternion;   // Quaternion here = Auto (owner's)
		bool RemoveTargetShear = false;

		// Copy Scale
		float Power = 1.0f;
		bool MakeUniform = false;
		bool AddScale = false;   // legacy additive offset

		// Limits: per axis min/max (location, rotation in radians, or scale)
		bool UseMin[3] = { false, false, false }, UseMax[3] = { false, false, false };
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		bool LegacyRotationLimit = false;

		// Limit Distance
		enum class DistanceMode : uint8_t { Inside, Outside, OnSurface };
		DistanceMode DistMode = DistanceMode::Inside;
		float Distance = 1.0f;
		bool UseSoft = false;
		float Soft = 0.0f;

		// Tracking
		TrackAxis Track = TrackAxis::Y;
		TrackAxis Up = TrackAxis::Z;      // Track To up axis (X, Y, Z)
		TrackAxis Lock = TrackAxis::Z;    // Locked Track locked axis (X, Y, Z)
		bool TargetZ = false;             // Track To: use the target's Z as up

		// Stretch To
		float RestLength = 0.0f;          // 0 = measure on first evaluation
		float Bulge = 1.0f;
		bool UseBulgeMin = false, UseBulgeMax = false;
		float BulgeMin = 1.0f, BulgeMax = 1.0f, BulgeSmooth = 0.0f;
		enum class Volume : uint8_t { XZ, X, Z, None };
		Volume VolumeMode = Volume::XZ;
		enum class KeepAxis : uint8_t { PlaneX, PlaneZ, SwingY };
		KeepAxis Keep = KeepAxis::PlaneX;

		// Child Of: which channels the parent affects and the inverse matrix
		bool ChildLoc[3] = { true, true, true }, ChildRot[3] = { true, true, true }, ChildScale[3] = { true, true, true };
		glm::mat4 InverseMatrix{ 1.0f };
		bool SetInversePending = false;

		// Transformation: map from target channel ranges to owner channel ranges
		enum class Channel : uint8_t { Location, Rotation, Scale };
		Channel MapFrom = Channel::Location, MapTo = Channel::Location;
		glm::vec3 FromMin{ 0.0f }, FromMax{ 0.0f }, ToMin{ 0.0f }, ToMax{ 0.0f };
		int MapAxis[3] = { 0, 1, 2 };     // which source axis drives each destination axis
		bool Extrapolate = false;
		// How a target rotation is read: 0 auto (owner order), 1..6 Euler orders, 7 quaternion,
		// 8..10 swing + twist around X, Y, Z
		uint8_t FromRotationMode = 0;
		Mix MixLocation = Mix::Add, MixRotation = Mix::Add, MixScale = Mix::Replace;

		// Maintain Volume
		enum class VolumeKind : uint8_t { Strict, Uniform, SingleAxis };
		VolumeKind VolumeType = VolumeKind::Strict;
		int FreeAxis = 1;
		float VolumeValue = 1.0f;

		// Floor
		float Offset = 0.0f;
		bool UseRotation = false;

		// IK
		int ChainLength = 0;              // 0 = up to the root
		bool UseTail = true;
		bool UseStretch = true;
		bool UseRotationTarget = false;   // also match the target's rotation
		float Weight = 1.0f, OrientWeight = 0.0f;
		float PoleAngle = 0.0f;
		int Iterations = 500;
		float Tolerance = 1e-5f;
	};

	// Per-bone IK settings (Blender's pose bone IK panel)
	struct IKLimits {
		bool Lock[3] = { false, false, false };
		bool Limit[3] = { false, false, false };
		glm::vec3 Min{ -3.14159265f }, Max{ 3.14159265f };
		glm::vec3 Stiffness{ 0.0f };
		float Stretch = 0.0f;
	};

	struct BoneConstraints {
		std::vector<Constraint> List;
		IKLimits IK;
	};

	// Everything constraints evaluate against
	struct RigContext {
		glm::mat4 ObjectMatrix{ 1.0f };   // world matrix of the armature's object
		// World matrix of an external target (entity, bone name); false if it doesn't exist
		std::function<bool(const ConstraintTarget&, glm::mat4&)> ResolveExternal;
	};

	class RigEvaluator {
	public:
		// Resolves target bone names and the order bones must be evaluated in (parents and
		// constraint targets first). Call after the armature or constraints change.
		// `extraDeps[i]` lists more bones bone i waits for (drivers reading them).
		void Prepare(const Armature& armature, std::vector<BoneConstraints>& constraints,
			const std::vector<std::vector<int>>& extraDeps = {});

		// Evaluates the pose: channels, parent inheritance, constraints and IK.
		// `beforeBone` runs right before each bone is evaluated (its drivers).
		void Evaluate(const Armature& armature, Pose& pose, std::vector<BoneConstraints>& constraints, const RigContext& context,
			const std::function<void(int)>& beforeBone = {});

		const std::vector<int>& Order() const { return m_Order; }

	private:
		std::vector<int> m_Order;
		std::vector<std::vector<int>> m_ExtraDeps;
	};

	namespace ConstraintMath {
		// Blender's space conversion for a bone's matrix
		void ConvertSpace(const Armature& armature, const Pose& pose, const RigContext& ctx, int bone,
			int ownerBone, glm::mat4& m, ConstraintSpace from, ConstraintSpace to);
		// Applies one constraint to `matrix` (already in the owner space)
		void Solve(const Constraint& c, glm::mat4& matrix, const glm::mat4* target, RotationMode ownerOrder, RotationMode targetOrder);
		// Matrix interpolation used for influence (polar decomposition, like Blender)
		glm::mat4 Interpolate(const glm::mat4& a, const glm::mat4& b, float t);
	}
}
