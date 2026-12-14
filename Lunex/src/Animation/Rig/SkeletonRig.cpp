#include "stpch.h"
#include "SkeletonRig.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <unordered_set>

namespace Lunex::Anim {

	namespace {
		glm::mat4 ToMatrix(const NodeTRS& n) {
			return glm::translate(glm::mat4(1.0f), n.Translation) * glm::toMat4(n.Rotation) * glm::scale(glm::mat4(1.0f), n.Scale);
		}

		// Splits a node frame into a right-handed orthonormal rest frame and what's left
		// (scale, mirroring, shear) as a matrix applied after it
		void SplitFrame(const glm::mat4& m, glm::mat3& rot) {
			glm::vec3 x(m[0]), y(m[1]), z(m[2]);
			if (glm::length(y) < 1e-12f) y = glm::vec3(0.0f, 1.0f, 0.0f);
			y = glm::normalize(y);
			x = x - y * glm::dot(x, y);
			if (glm::length(x) < 1e-6f) x = glm::abs(y.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
			x = glm::normalize(x - y * glm::dot(x, y));
			z = glm::cross(x, y);
			rot = glm::mat3(x, y, z);
		}
	}

	std::shared_ptr<SkeletonRig> SkeletonRig::Build(const Skeleton& skeleton) {
		auto rig = std::make_shared<SkeletonRig>();
		const int n = int(skeleton.Nodes.size());
		std::vector<NodeTRS> bind(n);
		std::vector<glm::mat4> model(n);
		for (int i = 0; i < n; i++) {
			const glm::mat4& l = skeleton.Nodes[i].LocalBindTransform;
			const int parent = skeleton.Nodes[i].Parent;
			model[i] = (parent >= 0 && parent < i ? model[parent] : skeleton.GlobalInverse) * l;
		}

		// Length: distance to the farthest direct child, or a fraction of the parent's
		std::vector<float> length(n, 0.0f);
		for (int i = 0; i < n; i++) {
			const int p = skeleton.Nodes[i].Parent;
			if (p >= 0) length[p] = std::max(length[p], glm::length(glm::vec3(model[i][3]) - glm::vec3(model[p][3])));
		}

		auto arm = std::make_shared<Armature>();
		std::unordered_set<std::string> used;
		std::vector<glm::mat3> rests(n);
		for (int i = 0; i < n; i++) {
			glm::mat3 rot;
			SplitFrame(model[i], rot);
			rests[i] = rot;
			float len = length[i];
			if (len < 1e-5f) {
				const int p = skeleton.Nodes[i].Parent;
				len = p >= 0 && length[p] > 1e-5f ? length[p] * 0.5f : 0.1f;
			}
			length[i] = len;
			std::string name = skeleton.Nodes[i].Name.empty() ? "Bone" : skeleton.Nodes[i].Name;
			if (used.count(name)) { int k = 1; while (used.count(name + "." + std::to_string(k))) k++; name += "." + std::to_string(k); }
			used.insert(name);
			Bone b;
			b.Name = name;
			b.Parent = skeleton.Nodes[i].Parent;
			b.Head = glm::vec3(model[i][3]);
			b.Tail = b.Head + rot[1] * len;
			b.Roll = RigMath::Mat3VecToRoll(rot, rot[1]);
			b.Deform = skeleton.Nodes[i].BoneIndex >= 0;
			b.Connected = false;   // node offsets are kept exactly, never snapped to a tail
			arm->Bones.push_back(std::move(b));
		}
		// Keep the node names to map back after Rebuild reorders
		std::vector<std::string> names(n);
		for (int i = 0; i < n; i++) names[i] = arm->Bones[i].Name;
		arm->Rebuild();

		rig->m_Armature = arm;
		rig->m_BoneOfNode.assign(n, -1);
		rig->m_NodeOfBone.assign(n, -1);
		rig->m_PostScale.assign(n, glm::mat4(1.0f));
		rig->m_InvPostScale.assign(n, glm::mat4(1.0f));
		for (int i = 0; i < n; i++) {
			const int b = arm->Find(names[i]);
			rig->m_BoneOfNode[i] = b;
			rig->m_NodeOfBone[b] = i;
			// What the rest frame misses of the node's bind frame
			glm::mat4 post = arm->Bones[b].InverseRest * model[i];
			post[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
			rig->m_PostScale[b] = post;
			rig->m_InvPostScale[b] = glm::inverse(post);
		}
		return rig;
	}

	void SkeletonRig::PoseFromNodes(const Skeleton& skeleton, const std::vector<NodeTRS>& local, Pose& pose) const {
		const int n = int(std::min(local.size(), m_BoneOfNode.size()));
		if (pose.Channels.size() != m_Armature->Bones.size()) pose.Resize(*m_Armature);
		std::vector<glm::mat4> model(n);
		for (int i = 0; i < n; i++) {
			const int parent = skeleton.Nodes[i].Parent;
			model[i] = (parent >= 0 && parent < i ? model[parent] : skeleton.GlobalInverse) * ToMatrix(local[i]);
		}
		// Bones are parents-first, so each parent's pose matrix is set before its children use it
		for (int b = 0; b < int(m_Armature->Bones.size()); b++) {
			const int node = m_NodeOfBone[b];
			if (node < 0 || node >= n) continue;
			PoseChannel& ch = pose.Channels[b];
			const glm::mat4 poseMatrix = model[node] * m_InvPostScale[b];
			Pose::ApplyChannelMatrix(ch, pose.PoseToChannel(*m_Armature, b, poseMatrix));
			ch.PoseMatrix = poseMatrix;
		}
	}

	void SkeletonRig::NodesFromPose(const Pose& pose, std::vector<glm::mat4>& modelSpace) const {
		modelSpace.resize(m_BoneOfNode.size());
		for (size_t i = 0; i < m_BoneOfNode.size(); i++) {
			const int b = m_BoneOfNode[i];
			modelSpace[i] = (b >= 0 && b < int(pose.Channels.size())) ? pose.Channels[b].PoseMatrix * m_PostScale[b] : glm::mat4(1.0f);
		}
	}
}
