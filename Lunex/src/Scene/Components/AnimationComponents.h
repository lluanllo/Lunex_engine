#pragma once

/**
 * @file AnimationComponents.h
 * @brief Skeletal animation playback and inverse kinematics.
 */

#include "Core/Core.h"
#include "Resources/Animation/Animation.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Lunex {

	// ========================================================================
	// ANIMATION
	// ========================================================================

	/**
	 * @struct AnimatorComponent
	 * @brief Plays skeletal animation clips of the entity's (skinned) MeshComponent model
	 */
	struct AnimatorComponent {
		int   ClipIndex = 0;            // index into Model::GetAnimations()
		float Speed = 1.0f;
		bool  Loop = true;
		bool  PlayOnStart = true;
		bool  PreviewInEditor = false;  // advance time in Edit mode too
		float BlendDuration = 0.25f;    // crossfade time when switching clips (seconds)

		// Editor debug views
		bool  ShowSkeleton = false;     // draw bones in the viewport
		int   DebugWeightsBone = -1;    // >= 0: show that bone's vertex weights as a heatmap

		// Authored clips (.luanim, paths relative to the asset dir or absolute). They are
		// listed after the model's own clips: ClipIndex >= modelClipCount selects one.
		std::vector<std::string> AnimationAssets;

		// Runtime IK: after sampling, each chain bends so EndBone reaches the target entity
		struct IKChain {
			std::string EndBone;        // e.g. "mixamorig:LeftHand"
			int ChainLength = 2;        // joints above the end bone (2 = arm/leg)
			uint64_t TargetEntity = 0;  // UUID of the entity to reach
			float Weight = 1.0f;
			bool Enabled = true;
		};
		std::vector<IKChain> IKChains;

		// Animation editor: when set, this pose is shown instead of the sampled clip
		bool UseEditPose = false;
		std::vector<NodeTRS> EditPose;
		int EditorSelectedNode = -1;    // bone highlighted in the skeleton overlay (not serialized)

		// Runtime (not serialized)
		float Time = 0.0f;
		bool  Playing = false;
		int   PreviousClip = -1;        // clip fading out (crossfade), -1 = none
		float PreviousTime = 0.0f;
		float BlendElapsed = 0.0f;
		std::vector<NodeTRS> Pose;             // local pose of this frame (a ragdoll may replace it)
		std::vector<glm::mat4> BoneMatrices;   // skinning palette for this frame
		std::vector<glm::mat4> NodeTransforms; // model-space node transforms (skeleton view)

		// Start a clip from the beginning (crossfades from the current one if it was playing)
		void Play(int clip = -1) {
			if (clip >= 0 && clip != ClipIndex && Playing && BlendDuration > 0.0f) {
				PreviousClip = ClipIndex;
				PreviousTime = Time;
				BlendElapsed = 0.0f;
			}
			if (clip >= 0) ClipIndex = clip;
			Time = 0.0f;
			Playing = true;
		}
		void Stop() { Playing = false; Time = 0.0f; PreviousClip = -1; }

		AnimatorComponent() = default;
		AnimatorComponent(const AnimatorComponent&) = default;
	};

}
