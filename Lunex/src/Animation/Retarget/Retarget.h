#pragma once

/**
 * @file Retarget.h
 * @brief An animation of one humanoid skeleton played on another (Unreal's IK Retargeter,
 * Blender's retargeting add-ons), whatever their names, proportions, rest poses and axes.
 *
 * Each mapped bone of the target turns, in the model's space, as its source bone turns away
 * from its rest. The two characters' frames (up and side, from hips, head and legs) are lined
 * up first, so a Z-up model drives a Y-up one. With MatchRestPose the target's rest bones are
 * first aimed where the source's point (a T-pose source on an A-pose target), so every mapped
 * bone ends up pointing exactly where its source bone points. The hips move as the source's,
 * scaled by the ratio of hip heights. Unmapped bones keep their rest.
 */

#include "Humanoid.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Lunex::Anim {

	struct RetargetOptions {
		bool MatchRestPose = true;     // aim the target's rest bones as the source's first
		bool MoveHips = true;          // the hips follow the source's motion (else they stay at rest)
		float HipsScale = 0.0f;        // 0: target hip height / source hip height
		bool Fingers = true;
	};

	class Retargeter {
	public:
		bool Init(const Skeleton& source, const HumanoidMap& sourceMap, const Skeleton& target, const HumanoidMap& targetMap,
			const RetargetOptions& options = {});
		// The target's local pose for a source local pose (both indexed by skeleton node)
		void Apply(const std::vector<NodeTRS>& sourceLocal, std::vector<NodeTRS>& targetLocal) const;

		const std::string& Error() const { return m_Error; }
		int MappedBones() const { return m_Mapped; }
		float HipsScale() const { return m_HipsScale; }
		int SourceOf(int targetNode) const { return targetNode >= 0 && targetNode < static_cast<int>(m_SourceOf.size()) ? m_SourceOf[static_cast<size_t>(targetNode)] : -1; }

		// Model-space node matrices of a local pose (GlobalInverse applied), as the animator computes them
		static void ModelSpace(const Skeleton& skeleton, const std::vector<NodeTRS>& local, std::vector<glm::mat4>& out);
		static std::vector<NodeTRS> RestPose(const Skeleton& skeleton);

	private:
		const Skeleton* m_Source = nullptr;
		const Skeleton* m_Target = nullptr;
		RetargetOptions m_Options;
		std::vector<int> m_SourceOf;            // per target node
		std::vector<glm::quat> m_Offset;        // per target node: rest aim (target model space)
		std::vector<glm::quat> m_SourceRestRot, m_TargetRestRot;
		std::vector<NodeTRS> m_TargetRest;
		glm::vec3 m_SourceHipsRest{ 0.0f }, m_TargetHipsRest{ 0.0f };
		glm::quat m_Frame{ 1.0f, 0.0f, 0.0f, 0.0f };   // target frame -> source frame
		int m_SourceHips = -1, m_TargetHips = -1, m_Mapped = 0;
		float m_HipsScale = 1.0f;
		std::string m_Error;
	};

	// Samples `sampleSource(seconds, localPose)` every 1/fps from 0 to duration and returns the
	// target's clip (one key per frame and node that moves), ready for BakeClip
	AnimationClip RetargetClip(const Retargeter& retargeter, const Skeleton& target, float duration, float fps,
		const std::function<void(float, std::vector<NodeTRS>&)>& sampleSource, const std::string& name);
}
