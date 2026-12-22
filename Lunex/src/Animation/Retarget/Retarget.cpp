#include "stpch.h"
#include "Retarget.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::Anim {

	namespace {
		glm::mat4 ToMatrix(const NodeTRS& n) {
			return glm::translate(glm::mat4(1.0f), n.Translation) * glm::toMat4(n.Rotation) * glm::scale(glm::mat4(1.0f), n.Scale);
		}

		// The rotation of a matrix that may carry scale (FBX centimetres)
		glm::quat RotationOf(const glm::mat4& m) {
			glm::mat3 r(m);
			for (int i = 0; i < 3; i++) { const float l = glm::length(r[i]); if (l > 1e-12f) r[i] /= l; }
			return glm::normalize(glm::quat_cast(r));
		}

		glm::quat Between(const glm::vec3& from, const glm::vec3& to) {
			const float lf = glm::length(from), lt = glm::length(to);
			if (lf < 1e-9f || lt < 1e-9f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
			return glm::rotation(from / lf, to / lt);
		}

		// The role whose head the bone points to, for the rest aim
		HumanBone Next(HumanBone b) {
			using H = HumanBone;
			switch (b) {
				case H::Hips: return H::Spine;
				case H::Spine: return H::Chest;
				case H::Chest: return H::UpperChest;
				case H::UpperChest: return H::Neck;
				case H::Neck: return H::Head;
				case H::LeftShoulder: return H::LeftUpperArm;
				case H::LeftUpperArm: return H::LeftLowerArm;
				case H::LeftLowerArm: return H::LeftHand;
				case H::LeftHand: return H::LeftMiddle1;
				case H::RightShoulder: return H::RightUpperArm;
				case H::RightUpperArm: return H::RightLowerArm;
				case H::RightLowerArm: return H::RightHand;
				case H::RightHand: return H::RightMiddle1;
				case H::LeftUpperLeg: return H::LeftLowerLeg;
				case H::LeftLowerLeg: return H::LeftFoot;
				case H::LeftFoot: return H::LeftToes;
				case H::RightUpperLeg: return H::RightLowerLeg;
				case H::RightLowerLeg: return H::RightFoot;
				case H::RightFoot: return H::RightToes;
				default: break;
			}
			const int i = static_cast<int>(b);
			if (b >= H::LeftThumb1 && b <= H::RightLittle3 && (i - static_cast<int>(H::LeftThumb1)) % 3 < 2) return static_cast<HumanBone>(i + 1);
			return H::Count;
		}

		// The character's frame: side (left), up, forward, from the rest pose
		bool Frame(const HumanoidMap& map, const std::vector<glm::mat4>& model, glm::mat3& out) {
			auto at = [&](HumanBone b) { return glm::vec3(model[static_cast<size_t>(map[b])][3]); };
			if (map[HumanBone::Hips] < 0 || map[HumanBone::Head] < 0) return false;
			const glm::vec3 up = glm::normalize(at(HumanBone::Head) - at(HumanBone::Hips));
			glm::vec3 side(0.0f);
			if (map[HumanBone::LeftUpperLeg] >= 0 && map[HumanBone::RightUpperLeg] >= 0) side = at(HumanBone::LeftUpperLeg) - at(HumanBone::RightUpperLeg);
			if (glm::length(side) < 1e-6f && map[HumanBone::LeftUpperArm] >= 0 && map[HumanBone::RightUpperArm] >= 0) side = at(HumanBone::LeftUpperArm) - at(HumanBone::RightUpperArm);
			side -= up * glm::dot(side, up);
			if (glm::length(side) < 1e-6f) return false;
			side = glm::normalize(side);
			out = glm::mat3(side, up, glm::cross(side, up));
			return true;
		}
	}

	void Retargeter::ModelSpace(const Skeleton& skeleton, const std::vector<NodeTRS>& local, std::vector<glm::mat4>& out) {
		const size_t n = std::min(skeleton.Nodes.size(), local.size());
		std::vector<glm::mat4> global(n);
		out.resize(n);
		for (size_t i = 0; i < n; i++) {
			const int parent = skeleton.Nodes[i].Parent;
			global[i] = parent >= 0 ? global[static_cast<size_t>(parent)] * ToMatrix(local[i]) : ToMatrix(local[i]);
			out[i] = skeleton.GlobalInverse * global[i];
		}
	}

	std::vector<NodeTRS> Retargeter::RestPose(const Skeleton& skeleton) {
		std::vector<NodeTRS> rest(skeleton.Nodes.size());
		for (size_t i = 0; i < rest.size(); i++) {
			glm::vec3 skew;
			glm::vec4 perspective;
			glm::decompose(skeleton.Nodes[i].LocalBindTransform, rest[i].Scale, rest[i].Rotation, rest[i].Translation, skew, perspective);
			rest[i].Rotation = glm::normalize(rest[i].Rotation);
		}
		return rest;
	}

	bool Retargeter::Init(const Skeleton& source, const HumanoidMap& sourceMap, const Skeleton& target, const HumanoidMap& targetMap, const RetargetOptions& options) {
		m_Source = &source;
		m_Target = &target;
		m_Options = options;
		m_Error.clear();
		if (!sourceMap.IsBody()) { m_Error = "The source is not a humanoid skeleton (hips, head, arms and legs not found)"; return false; }
		if (!targetMap.IsBody()) { m_Error = "The target is not a humanoid skeleton (hips, head, arms and legs not found)"; return false; }

		const std::vector<NodeTRS> sourceRest = RestPose(source);
		m_TargetRest = RestPose(target);
		std::vector<glm::mat4> sourceModel, targetModel;
		ModelSpace(source, sourceRest, sourceModel);
		ModelSpace(target, m_TargetRest, targetModel);
		m_SourceRestRot.resize(sourceModel.size());
		for (size_t i = 0; i < sourceModel.size(); i++) m_SourceRestRot[i] = RotationOf(sourceModel[i]);
		m_TargetRestRot.resize(targetModel.size());
		for (size_t i = 0; i < targetModel.size(); i++) m_TargetRestRot[i] = RotationOf(targetModel[i]);

		glm::mat3 sourceFrame, targetFrame;
		if (!Frame(sourceMap, sourceModel, sourceFrame) || !Frame(targetMap, targetModel, targetFrame)) { m_Error = "Could not tell up and side of the characters"; return false; }
		m_Frame = glm::normalize(glm::quat_cast(sourceFrame * glm::transpose(targetFrame)));

		m_SourceOf.assign(target.Nodes.size(), -1);
		m_Offset.assign(target.Nodes.size(), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
		m_Mapped = 0;
		auto head = [](const std::vector<glm::mat4>& m, int node) { return glm::vec3(m[static_cast<size_t>(node)][3]); };
		auto firstChild = [](const Skeleton& s, const std::vector<glm::mat4>& m, int node) {
			for (size_t c = 0; c < s.Nodes.size(); c++)
				if (s.Nodes[c].Parent == node && glm::length(glm::vec3(m[c][3]) - glm::vec3(m[static_cast<size_t>(node)][3])) > 1e-6f) return static_cast<int>(c);
			return -1;
		};
		const glm::quat toTarget = glm::conjugate(m_Frame);
		for (size_t b = 0; b < kHumanBoneCount; b++) {
			const HumanBone role = static_cast<HumanBone>(b);
			if (!options.Fingers && role >= HumanBone::LeftThumb1) continue;
			const int s = sourceMap.Node[b], t = targetMap.Node[b];
			if (s < 0 || t < 0) continue;
			m_SourceOf[static_cast<size_t>(t)] = s;
			m_Mapped++;
			if (!options.MatchRestPose) continue;
			// Where each rest bone points: to the next role's head, else to its first child
			int sNext = -1, tNext = -1;
			const HumanBone next = Next(role);
			if (next != HumanBone::Count && sourceMap[next] >= 0 && targetMap[next] >= 0) { sNext = sourceMap[next]; tNext = targetMap[next]; }
			if (sNext < 0 || tNext < 0) { sNext = firstChild(source, sourceModel, s); tNext = firstChild(target, targetModel, t); }
			if (sNext < 0 || tNext < 0) continue;
			const glm::vec3 sourceDir = toTarget * (head(sourceModel, sNext) - head(sourceModel, s));
			const glm::vec3 targetDir = head(targetModel, tNext) - head(targetModel, t);
			m_Offset[static_cast<size_t>(t)] = Between(targetDir, sourceDir);
		}

		m_SourceHips = sourceMap[HumanBone::Hips];
		m_TargetHips = targetMap[HumanBone::Hips];
		m_SourceHipsRest = head(sourceModel, m_SourceHips);
		m_TargetHipsRest = head(targetModel, m_TargetHips);
		// Hip height over the feet (or over the model's origin)
		auto height = [&](const HumanoidMap& map, const std::vector<glm::mat4>& model, const glm::mat3& frame) {
			const glm::vec3 hips = head(model, map[HumanBone::Hips]);
			float ground = 0.0f;
			int feet = 0;
			for (HumanBone f : { HumanBone::LeftFoot, HumanBone::RightFoot })
				if (map[f] >= 0) { ground += glm::dot(head(model, map[f]), frame[1]); feet++; }
			const float base = feet ? ground / static_cast<float>(feet) : 0.0f;
			return glm::dot(hips, frame[1]) - base;
		};
		const float sourceHeight = height(sourceMap, sourceModel, sourceFrame), targetHeight = height(targetMap, targetModel, targetFrame);
		m_HipsScale = options.HipsScale > 0.0f ? options.HipsScale : (std::abs(sourceHeight) > 1e-6f ? targetHeight / sourceHeight : 1.0f);
		return true;
	}

	void Retargeter::Apply(const std::vector<NodeTRS>& sourceLocal, std::vector<NodeTRS>& targetLocal) const {
		const Skeleton& target = *m_Target;
		targetLocal = m_TargetRest;
		std::vector<glm::mat4> sourceModel;
		ModelSpace(*m_Source, sourceLocal, sourceModel);
		const glm::quat toTarget = glm::conjugate(m_Frame);

		// Target world (model space) matrices, parents first
		std::vector<glm::mat4> global(target.Nodes.size());
		for (size_t i = 0; i < target.Nodes.size(); i++) {
			const int parent = target.Nodes[i].Parent;
			const glm::mat4 parentModel = parent >= 0 ? global[static_cast<size_t>(parent)] : target.GlobalInverse;
			const int s = m_SourceOf[i];
			if (s >= 0 && static_cast<size_t>(s) < sourceModel.size()) {
				// The source bone's turn away from its rest, in the target's frame, on the aimed rest
				const glm::quat delta = RotationOf(sourceModel[static_cast<size_t>(s)]) * glm::conjugate(m_SourceRestRot[static_cast<size_t>(s)]);
				const glm::quat world = (toTarget * delta * m_Frame) * m_Offset[i] * m_TargetRestRot[i];
				targetLocal[i].Rotation = glm::normalize(glm::conjugate(RotationOf(parentModel)) * world);
				if (static_cast<int>(i) == m_TargetHips && m_Options.MoveHips) {
					const glm::vec3 moved = glm::vec3(sourceModel[static_cast<size_t>(s)][3]) - m_SourceHipsRest;
					const glm::vec3 wanted = m_TargetHipsRest + (toTarget * moved) * m_HipsScale;
					targetLocal[i].Translation = glm::vec3(glm::inverse(parentModel) * glm::vec4(wanted, 1.0f));
				}
			}
			global[i] = parentModel * ToMatrix(targetLocal[i]);
		}
	}

	AnimationClip RetargetClip(const Retargeter& retargeter, const Skeleton& target, float duration, float fps,
		const std::function<void(float, std::vector<NodeTRS>&)>& sampleSource, const std::string& name) {
		AnimationClip clip;
		clip.Name = name;
		clip.TicksPerSecond = fps;
		const int frames = std::max(1, static_cast<int>(std::ceil(duration * fps - 1e-4f)));
		clip.DurationTicks = static_cast<float>(frames);
		std::vector<AnimationChannel> channels(target.Nodes.size());
		for (size_t i = 0; i < channels.size(); i++) channels[i].NodeIndex = static_cast<int>(i);
		std::vector<NodeTRS> source, out;
		for (int f = 0; f <= frames; f++) {
			const float seconds = std::min(static_cast<float>(f) / fps, duration);
			sampleSource(seconds, source);
			retargeter.Apply(source, out);
			for (size_t i = 0; i < channels.size() && i < out.size(); i++) {
				if (retargeter.SourceOf(static_cast<int>(i)) < 0) continue;   // unmapped: rest
				channels[i].Positions.push_back({ static_cast<float>(f), out[i].Translation });
				// Same hemisphere as the last key: interpolation takes the short way
				glm::quat q = out[i].Rotation;
				if (!channels[i].Rotations.empty() && glm::dot(channels[i].Rotations.back().Value, q) < 0.0f) q = -q;
				channels[i].Rotations.push_back({ static_cast<float>(f), q });
				channels[i].Scales.push_back({ static_cast<float>(f), out[i].Scale });
			}
		}
		for (auto& ch : channels) if (!ch.Rotations.empty()) clip.Channels.push_back(std::move(ch));
		return clip;
	}
}
