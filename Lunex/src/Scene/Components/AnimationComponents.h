#pragma once

/**
 * @file AnimationComponents.h
 * @brief Skeletal animation playback and inverse kinematics.
 */

#include "Core/Core.h"
#include "Resources/Animation/Animation.h"
#include "Animation/Rig/RigInstance.h"
#include "Animation/Rig/SkeletonRig.h"
#include <memory>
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

	/**
	 * @struct RigComponent
	 * @brief Blender-style rigging on top of the animator's pose: bone constraints, IK, drivers
	 * and custom properties, evaluated every frame after the clip is sampled.
	 *
	 * The armature comes from the model's skeleton (one bone per node). Constraint and driver
	 * targets outside this rig name other entities by UUID.
	 */
	struct RigComponent {
		bool Enabled = true;
		float FrameRate = 24.0f;    // what drivers see as `frame` per second of animation time

		struct BoneSetup {
			std::string Bone;
			Anim::RotationMode Mode = Anim::RotationMode::Quaternion;
			std::vector<Anim::Constraint> Constraints;
			Anim::IKLimits IK;
		};
		std::vector<BoneSetup> Bones;              // only bones with something set
		std::vector<Anim::DrivenProperty> Drivers;

		struct Property {
			std::string Bone;                      // empty: on the object
			std::string Name;
			float Value = 0.0f;
			float Min = 0.0f, Max = 1.0f;
		};
		std::vector<Property> Properties;

		// Bump after changing Bones, Drivers or Properties so the runtime rig is rebuilt
		uint32_t Revision = 0;

		// Runtime (not serialized, not copied)
		std::shared_ptr<Anim::SkeletonRig> Bridge;
		std::shared_ptr<Anim::RigInstance> Instance;
		const void* BuiltFor = nullptr;
		uint32_t BuiltRevision = ~0u;
		std::vector<std::string> Errors;
		std::string EditorBone;                    // bone shown in the inspector

		BoneSetup* FindBone(const std::string& bone) {
			for (auto& b : Bones) if (b.Bone == bone) return &b;
			return nullptr;
		}
		BoneSetup& GetOrAddBone(const std::string& bone) {
			if (BoneSetup* b = FindBone(bone)) return *b;
			Bones.push_back({ bone });
			return Bones.back();
		}

		// Live value of a custom property (scripts drive rigs through these)
		void SetProperty(const std::string& name, float value, const std::string& bone = {}) {
			for (auto& p : Properties) if (p.Name == name && p.Bone == bone) { p.Value = value; break; }
			if (Instance) Instance->SetProperty(bone, name, value);
		}
		float GetProperty(const std::string& name, const std::string& bone = {}) const {
			if (Instance) {
				auto it = Instance->Properties.find(Anim::AnimState::CustomKey(bone, name));
				if (it != Instance->Properties.end()) return it->second;
			}
			for (const auto& p : Properties) if (p.Name == name && p.Bone == bone) return p.Value;
			return 0.0f;
		}

		RigComponent() = default;
		RigComponent(const RigComponent& o) { *this = o; }
		RigComponent& operator=(const RigComponent& o) {
			if (this == &o) return *this;
			Enabled = o.Enabled; FrameRate = o.FrameRate;
			Bones = o.Bones; Drivers = o.Drivers; Properties = o.Properties;
			Revision = o.Revision;
			Bridge.reset(); Instance.reset(); BuiltFor = nullptr; BuiltRevision = ~0u; Errors.clear(); EditorBone.clear();
			return *this;
		}
	};

}
