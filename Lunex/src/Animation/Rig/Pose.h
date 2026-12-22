#pragma once

/**
 * @file Pose.h
 * @brief The animated state of an armature, like Blender's pose: one channel per bone with
 * location, rotation (in any rotation mode) and scale relative to the rest pose, and the
 * evaluation that turns them into armature-space bone matrices the way Blender does
 * (where_is_pose_bone), parent inheritance modes included.
 *
 * Constraints run per bone after its transform is known, through ConstraintSolver; the
 * Constraints module provides the solver.
 */

#include "Armature.h"
#include "RigMath.h"

#include <glm/glm.hpp>

#include <functional>
#include <vector>

namespace Lunex::Anim {

	struct PoseChannel {
		glm::vec3 Location{ 0.0f };
		Quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };     // used in Quaternion mode
		glm::vec3 Euler{ 0.0f };                     // used in the Euler modes
		glm::vec3 AxisAngleAxis{ 0.0f, 1.0f, 0.0f }; // used in AxisAngle mode
		float AxisAngle = 0.0f;
		glm::vec3 Scale{ 1.0f };
		RotationMode Mode = RotationMode::Quaternion;

		// B-Bone pose (curve in/out, roll, ease, scale) for bendy bones
		glm::vec2 CurveIn{ 0.0f }, CurveOut{ 0.0f };
		float RollIn = 0.0f, RollOut = 0.0f;
		float EaseIn = 0.0f, EaseOut = 0.0f;
		glm::vec3 ScaleIn{ 1.0f }, ScaleOut{ 1.0f };

		// ---- results of evaluation
		glm::mat4 ChannelMatrix{ 1.0f };   // loc * rot * scale, relative to rest
		glm::mat4 PoseMatrix{ 1.0f };      // armature space
		glm::vec3 PoseHead{ 0.0f }, PoseTail{ 0.0f };

		glm::mat3 RotationMatrix() const;
		void SetRotationMatrix(const glm::mat3& m);   // writes into the active mode
		glm::mat4 LocalMatrix() const;                 // chan_mat as Blender builds it
	};

	// Matrix of a bone's parent transform, split the way Blender does it
	struct BoneParentTransform {
		glm::mat4 RotScale{ 1.0f };
		glm::mat4 Loc{ 1.0f };
		glm::vec3 PostScale{ 1.0f };

		glm::mat4 Apply(const glm::mat4& in) const;
		static BoneParentTransform FromMatrices(const Bone& bone, const glm::mat4& offset,
			const glm::mat4* parentRest, const glm::mat4* parentPose);
	};

	class Pose {
	public:
		std::vector<PoseChannel> Channels;

		// Called for each bone after its parent transform is applied; may change the matrix
		using ConstraintSolver = std::function<void(int bone, Pose& pose, glm::mat4& poseMatrix)>;

		void Resize(const Armature& armature);
		void Reset();   // rest pose

		// Evaluates every channel into armature-space matrices
		void Evaluate(const Armature& armature, const ConstraintSolver& constraints = {});
		// Re-evaluates one bone from its parent's current matrix (used by IK and editors)
		void EvaluateBone(const Armature& armature, int bone, const ConstraintSolver& constraints = {});

		// Parent transform for a bone given the current parent pose
		BoneParentTransform ParentTransform(const Armature& armature, int bone) const;

		// Skinning matrices: PoseMatrix * inverse(RestMatrix) per bone
		void SkinMatrices(const Armature& armature, std::vector<glm::mat4>& out) const;

		// Converts an armature-space matrix of a bone into its channel matrix (Blender's
		// BKE_armature_mat_pose_to_bone), and the reverse
		glm::mat4 PoseToChannel(const Armature& armature, int bone, const glm::mat4& poseMatrix) const;
		glm::mat4 ChannelToPose(const Armature& armature, int bone, const glm::mat4& channelMatrix) const;
		// Sets a channel's loc/rot/scale from a channel matrix
		static void ApplyChannelMatrix(PoseChannel& ch, const glm::mat4& m, bool useCompatibleEuler = true);
	};
}
