#include "stpch.h"
#include "Pose.h"

#include <cmath>

namespace Lunex::Anim {

	glm::mat3 PoseChannel::RotationMatrix() const {
		if (int(Mode) > 0) return RigMath::EulerToMat3(Euler, Mode);
		if (Mode == RotationMode::AxisAngle) return RigMath::AxisAngleToMat3(AxisAngleAxis, AxisAngle);
		return RigMath::QuatToMat3(RigMath::QuatNormalized(Rotation));
	}

	void PoseChannel::SetRotationMatrix(const glm::mat3& m) {
		if (int(Mode) > 0) Euler = RigMath::Mat3ToCompatibleEuler(m, Euler, Mode);
		else if (Mode == RotationMode::AxisAngle) RigMath::QuatToAxisAngle(RigMath::Mat3ToQuat(m), AxisAngleAxis, AxisAngle);
		else {
			Quat q = RigMath::Mat3ToQuat(m);
			// Keep the sign of the previous quaternion so interpolation doesn't flip
			if (glm::dot(q, Rotation) < 0.0f) q = -q;
			Rotation = q;
		}
	}

	glm::mat4 PoseChannel::LocalMatrix() const {
		glm::mat3 s(1.0f);
		s[0][0] = Scale.x; s[1][1] = Scale.y; s[2][2] = Scale.z;
		glm::mat4 m(RotationMatrix() * s);
		m[3] = glm::vec4(Location, 1.0f);
		return m;
	}

	glm::mat4 BoneParentTransform::Apply(const glm::mat4& in) const {
		glm::mat4 out = RotScale * in;
		out[3] = Loc * glm::vec4(glm::vec3(in[3]), 1.0f);
		RigMath::RescaleAxes(out, PostScale);
		return out;
	}

	BoneParentTransform BoneParentTransform::FromMatrices(const Bone& bone, const glm::mat4& offs,
		const glm::mat4* parentRest, const glm::mat4* parentPose) {
		BoneParentTransform bpt;
		const InheritScale mode = bone.Inherit;
		if (parentPose) {
			const bool useRotation = bone.InheritRotation;
			const bool full = useRotation && mode == InheritScale::Full;
			if (full) bpt.RotScale = *parentPose * offs;
			else {
				glm::mat4 tmat;
				if (useRotation) {
					tmat = *parentPose;
					switch (mode) {
					case InheritScale::Full:
					case InheritScale::FixShear: break;
					case InheritScale::None:
					case InheritScale::Average: RigMath::OrthogonalizeStable(tmat, 1, true); break;
					case InheritScale::Aligned:
						RigMath::OrthogonalizeStable(tmat, 1, false);
						bpt.PostScale = RigMath::NormalizeAxes(tmat);
						break;
					case InheritScale::NoneLegacy: RigMath::NormalizeAxes(tmat); break;
					}
				}
				else {
					tmat = *parentRest;
					switch (mode) {
					case InheritScale::Full: RigMath::RescaleAxes(tmat, RigMath::MatToSize(*parentPose)); break;
					case InheritScale::FixShear: RigMath::RescaleAxes(tmat, RigMath::MatToSizeFixShear(*parentPose)); break;
					case InheritScale::Aligned: bpt.PostScale = RigMath::MatToSizeFixShear(*parentPose); break;
					default: break;
					}
				}
				if (mode == InheritScale::Average) {
					const float f = std::cbrt(std::fabs(RigMath::MatToVolumeScale(*parentPose)));
					for (int i = 0; i < 3; i++) { tmat[i][0] *= f; tmat[i][1] *= f; tmat[i][2] *= f; }
				}
				bpt.RotScale = tmat * offs;
				if (mode == InheritScale::FixShear) RigMath::OrthogonalizeStable(bpt.RotScale, 1, false);
			}

			if (!bone.LocalLocation) {
				glm::mat4 boneLoc(1.0f);
				boneLoc[3] = glm::vec4(glm::vec3(*parentPose * glm::vec4(glm::vec3(offs[3]), 1.0f)), 1.0f);
				const glm::mat4 rot{ glm::mat3(*parentPose) };
				bpt.Loc = boneLoc * rot;
			}
			else if (!full) bpt.Loc = *parentPose * offs;
			else bpt.Loc = bpt.RotScale;
		}
		else {
			bpt.RotScale = offs;
			if (!bone.LocalLocation) {
				bpt.Loc = glm::mat4(1.0f);
				bpt.Loc[3] = offs[3];
			}
			else bpt.Loc = bpt.RotScale;
		}
		return bpt;
	}

	void Pose::Resize(const Armature& armature) {
		Channels.resize(armature.Bones.size());
	}

	void Pose::Reset() {
		for (PoseChannel& c : Channels) {
			const RotationMode mode = c.Mode;
			c = PoseChannel{};
			c.Mode = mode;
		}
	}

	BoneParentTransform Pose::ParentTransform(const Armature& armature, int i) const {
		const Bone& bone = armature.Bones[i];
		if (bone.Parent >= 0) {
			const Bone& parent = armature.Bones[bone.Parent];
			return BoneParentTransform::FromMatrices(bone, bone.RestOffset, &parent.RestMatrix, &Channels[bone.Parent].PoseMatrix);
		}
		return BoneParentTransform::FromMatrices(bone, bone.RestOffset, nullptr, nullptr);
	}

	void Pose::EvaluateBone(const Armature& armature, int i, const ConstraintSolver& constraints) {
		const Bone& bone = armature.Bones[i];
		PoseChannel& ch = Channels[i];
		ch.ChannelMatrix = ch.LocalMatrix();
		if (bone.Connected && bone.Parent >= 0) ch.ChannelMatrix[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);

		ch.PoseMatrix = ParentTransform(armature, i).Apply(ch.ChannelMatrix);

		if (constraints) {
			const glm::vec3 head(ch.PoseMatrix[3]);
			constraints(i, *this, ch.PoseMatrix);
			// Constraints can't break a connected chain
			if (bone.Connected && bone.Parent >= 0) ch.PoseMatrix[3] = glm::vec4(head, 1.0f);
		}

		ch.PoseHead = glm::vec3(ch.PoseMatrix[3]);
		ch.PoseTail = ch.PoseHead + glm::vec3(ch.PoseMatrix[1]) * bone.Length;
	}

	void Pose::Evaluate(const Armature& armature, const ConstraintSolver& constraints) {
		if (Channels.size() != armature.Bones.size()) Resize(armature);
		for (int i = 0; i < int(armature.Bones.size()); i++) EvaluateBone(armature, i, constraints);
	}

	void Pose::SkinMatrices(const Armature& armature, std::vector<glm::mat4>& out) const {
		out.resize(armature.Bones.size());
		for (size_t i = 0; i < armature.Bones.size(); i++)
			out[i] = Channels[i].PoseMatrix * armature.Bones[i].InverseRest;
	}

	glm::mat4 Pose::PoseToChannel(const Armature& armature, int bone, const glm::mat4& poseMatrix) const {
		// Blender's BKE_armature_mat_pose_to_bone: apply the inverted parent transform
		const BoneParentTransform bpt = ParentTransform(armature, bone);
		glm::mat4 out = glm::inverse(bpt.RotScale) * poseMatrix;
		out[3] = glm::inverse(bpt.Loc) * glm::vec4(glm::vec3(poseMatrix[3]), 1.0f);
		glm::vec3 inv;
		for (int i = 0; i < 3; i++) inv[i] = bpt.PostScale[i] != 0.0f ? 1.0f / bpt.PostScale[i] : 0.0f;
		RigMath::RescaleAxes(out, inv);
		return out;
	}

	glm::mat4 Pose::ChannelToPose(const Armature& armature, int bone, const glm::mat4& channelMatrix) const {
		return ParentTransform(armature, bone).Apply(channelMatrix);
	}

	void Pose::ApplyChannelMatrix(PoseChannel& ch, const glm::mat4& m, bool) {
		glm::vec3 loc, size;
		glm::mat3 rot;
		RigMath::Decompose(m, loc, rot, size);
		ch.Location = loc;
		ch.Scale = size;
		ch.SetRotationMatrix(rot);
	}
}
