#pragma once

/**
 * @file SkeletonRig.h
 * @brief Bridges an imported node skeleton (Resources/Animation) and a Blender-style armature.
 *
 * Every node becomes a bone with the same orientation, so a clip's local node poses turn
 * into pose channels and back without changing what the clip shows. Model space is the
 * armature space. Node bind transforms can carry scale (and mirroring), which a Blender rest
 * matrix can't; that part is kept per node as a post-scale applied after the bone's pose.
 */

#include "Armature.h"
#include "Pose.h"
#include "Resources/Animation/Animation.h"

#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace Lunex::Anim {

	class SkeletonRig {
	public:
		// Builds the armature for a skeleton (bone names are the node names, made unique)
		static std::shared_ptr<SkeletonRig> Build(const Skeleton& skeleton);

		const std::shared_ptr<Armature>& GetArmature() const { return m_Armature; }
		int BoneOfNode(int node) const { return node >= 0 && node < int(m_BoneOfNode.size()) ? m_BoneOfNode[node] : -1; }
		int NodeOfBone(int bone) const { return bone >= 0 && bone < int(m_NodeOfBone.size()) ? m_NodeOfBone[bone] : -1; }
		size_t NodeCount() const { return m_BoneOfNode.size(); }

		// Sets the pose channels so the evaluated pose (without constraints) reproduces the
		// local node pose. Also leaves each channel's PoseMatrix set to that unconstrained pose.
		void PoseFromNodes(const Skeleton& skeleton, const std::vector<NodeTRS>& local, Pose& pose) const;

		// Model-space node transforms of an evaluated pose
		void NodesFromPose(const Pose& pose, std::vector<glm::mat4>& modelSpace) const;

	private:
		std::shared_ptr<Armature> m_Armature;
		std::vector<int> m_BoneOfNode, m_NodeOfBone;
		std::vector<glm::mat4> m_PostScale;      // per bone: rest frame -> bind node frame
		std::vector<glm::mat4> m_InvPostScale;
	};
}
