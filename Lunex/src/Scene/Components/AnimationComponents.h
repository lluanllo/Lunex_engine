#pragma once

/**
 * @file AnimationComponents.h
 * @brief Skeletal animation playback and inverse kinematics.
 */

#include "Core/Core.h"
#include "Resources/Animation/Animation.h"
#include "Animation/Rig/RigInstance.h"
#include "Animation/Rig/SkeletonRig.h"
#include "Animation/Rig/RigSetup.h"
#include "Animation/Graph/AnimGraphInstance.h"
#include "Animation/Nla/Nla.h"
#include "Animation/Skin/SkinWeights.h"
#include "Animation/Skin/DualQuat.h"
#include "Animation/Shape/ShapeKeys.h"
#include "Animation/Rig/Metarig.h"
#include <atomic>
#include <unordered_map>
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
		bool  EditorPlaying = false;    // the Animation Editor's play button (not saved, not an undo step)
		float BlendDuration = 0.25f;    // crossfade time when switching clips (seconds)
		bool  PreserveVolume = false;   // dual quaternion skinning: twisted joints keep their thickness

		// Editor debug views
		bool  ShowSkeleton = false;     // draw bones in the viewport
		int   DebugWeightsBone = -1;    // >= 0: show that bone's vertex weights as a heatmap

		// Authored clips (.luanim, paths relative to the asset dir or absolute). They are
		// listed after the model's own clips: ClipIndex >= modelClipCount selects one.
		std::vector<std::string> AnimationAssets;

		// Animation graph (.luanimgraph): when set, its node graph (state machines, blends, bone
		// controllers) chooses and blends the clips (by clip name, or by asset path) instead of ClipIndex
		std::string Graph;

		// Nonlinear animation (Blender's NLA): tracks of clip strips, evaluated bottom to top. The clip
		// above (ClipIndex) is the active action and plays over them when NlaPlayActive is set.
		std::vector<Anim::NlaTrack> NlaTracks;
		bool NlaPlayActive = true;
		Anim::NlaBlend ActiveBlend = Anim::NlaBlend::Replace;
		float ActiveInfluence = 1.0f;

		// Root motion of graphs: the root bone's horizontal motion (and turning) moves the entity
		// (Apply) or is only taken off the bone (In Place) - RootMotionDelta has it either way
		Anim::RootMotionMode RootMotion = Anim::RootMotionMode::Off;
		std::string RootMotionBone;     // empty: the first bone (the hips of most rigs)
		bool RootMotionRotation = false;
		glm::vec3 RootMotionDelta{ 0.0f };   // this frame, world space (runtime)
		float RootMotionYaw = 0.0f;          // this frame, radians (runtime)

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
		bool EditorPoseMode = false;    // the viewport is in Pose mode on it: NodeTransforms are kept (not serialized)

		// Nodes that are not drawn, with all that hangs from them (runtime, from scripts and blueprints)
		std::vector<std::string> HiddenBones;
		void HideBone(const std::string& name, bool hide) {
			std::erase(HiddenBones, name);
			if (hide) HiddenBones.push_back(name);
		}

		// Clips a sequence plays over everything else (runtime, by order)
		struct CinematicClip { const void* Owner = nullptr; std::string Clip; float Time = 0.0f; bool Loop = false; float Weight = 1.0f; };
		std::vector<CinematicClip> Cinematic;
		void ClearCinematic(const void* owner) { std::erase_if(Cinematic, [owner](const CinematicClip& c) { return c.Owner == owner; }); }

		// Runtime (not serialized)
		float Time = 0.0f;
		bool  Playing = false;
		int   PreviousClip = -1;        // clip fading out (crossfade), -1 = none
		float PreviousTime = 0.0f;
		float BlendElapsed = 0.0f;
		std::vector<NodeTRS> Pose;             // local pose of this frame (a ragdoll may replace it)
		std::vector<glm::mat4> BoneMatrices;   // skinning palette for this frame
		// What the renderers upload: the palette, or packed dual quaternions with Preserve Volume
		const std::vector<glm::mat4>& SkinPalette() const {
			if (!PreserveVolume) return BoneMatrices;
			PackedBones = Anim::PackDualQuats(BoneMatrices);
			return PackedBones;
		}
		mutable std::vector<glm::mat4> PackedBones;
		std::vector<glm::mat4> NodeTransforms; // model-space node transforms (skeleton view, bone sockets)

		// Graph runtime (not serialized; a copied component starts its own)
		struct GraphRuntime {
			std::shared_ptr<Anim::AnimGraphInstance> Instance;
			std::shared_ptr<Anim::MotionSource> Source;
			std::shared_ptr<void> Asset;          // the AnimGraphAsset it runs (version checked every frame)
			uint64_t Version = 0;
			size_t ClipCount = 0;                 // clips resolved into Source (montages add more)
			const void* ModelPtr = nullptr;
			const void* RaycastFor = nullptr;     // the Instance that has its ground raycast
			GraphRuntime() = default;
			GraphRuntime(const GraphRuntime&) {}
			GraphRuntime(GraphRuntime&&) = default;
			GraphRuntime& operator=(GraphRuntime&&) = default;
			GraphRuntime& operator=(const GraphRuntime&) { Instance.reset(); Source.reset(); Asset.reset(); Version = 0; ClipCount = 0; ModelPtr = nullptr; RaycastFor = nullptr; return *this; }
		} GraphRun;
		std::unordered_map<std::string, float> PendingValues;   // set before the graph was running
		std::unordered_map<std::string, glm::vec3> PendingVectors;
		struct PendingMontage { std::string Clip; Anim::MontageSettings Settings; };
		std::vector<PendingMontage> PendingMontages;
		std::vector<std::string> Events;                         // notifies of this frame

		// Graph parameters (scripts and blueprints drive the graph through these)
		void SetParameter(const std::string& name, float value) {
			if (GraphRun.Instance && GraphRun.Instance->SetFloat(name, value)) return;
			PendingValues[name] = value;
		}
		float GetParameter(const std::string& name) const {
			const auto& inst = GraphRun.Instance;
			if (inst && inst->HasParameter(name)) return inst->Get(name);
			auto it = PendingValues.find(name);
			return it != PendingValues.end() ? it->second : 0.0f;
		}
		void SetVectorParameter(const std::string& name, const glm::vec3& value) {
			if (GraphRun.Instance && GraphRun.Instance->SetVector(name, value)) return;
			PendingVectors[name] = value;
		}
		glm::vec3 GetVectorParameter(const std::string& name) const {
			const auto& inst = GraphRun.Instance;
			if (inst && inst->HasParameter(name)) return inst->GetVector(name);
			auto it = PendingVectors.find(name);
			return it != PendingVectors.end() ? it->second : glm::vec3(0.0f);
		}
		bool HasEvent(const std::string& name) const {
			for (const auto& e : Events) if (e == name) return true;
			return false;
		}
		// Montages: a clip over a Slot of the graph (attacks, emotes, reactions)
		struct MontageLog { uint8_t Count = 0; bool Stop = false; std::string Clip; Anim::MontageSettings Settings; } Montages;   // the last one, for the network
		bool PlayMontage(const std::string& clip, const Anim::MontageSettings& settings = {}) {
			Montages = { static_cast<uint8_t>(Montages.Count == 255 ? 1 : Montages.Count + 1), false, clip, settings };
			if (GraphRun.Instance) return GraphRun.Instance->PlayMontage(clip, settings);
			PendingMontages.push_back({ clip, settings });
			return true;
		}
		void StopMontage(const std::string& slot = "", float blendOut = -1.0f) {
			Montages.Count = static_cast<uint8_t>(Montages.Count == 255 ? 1 : Montages.Count + 1);
			Montages.Stop = true;
			Montages.Settings.Slot = slot;
			if (GraphRun.Instance) GraphRun.Instance->StopMontage(slot, blendOut);
			else PendingMontages.clear();
		}
		bool IsMontagePlaying(const std::string& slot = "") const {
			if (GraphRun.Instance) return GraphRun.Instance->IsMontagePlaying(slot);
			for (const auto& m : PendingMontages) if (slot.empty() || m.Settings.Slot == slot) return true;
			return false;
		}
		// Montage sections (MontageSettings::Sections)
		bool JumpToSection(const std::string& section, const std::string& slot = "") {
			if (GraphRun.Instance) return GraphRun.Instance->JumpToSection(section, slot);
			for (auto& m : PendingMontages) if (slot.empty() || m.Settings.Slot == slot) { m.Settings.StartSection = section; return true; }
			return false;
		}
		bool SetNextSection(const std::string& section, const std::string& next, const std::string& slot = "") {
			return GraphRun.Instance && GraphRun.Instance->SetNextSection(section, next, slot);
		}
		std::string CurrentSection(const std::string& slot = "") const {
			return GraphRun.Instance ? GraphRun.Instance->CurrentSection(slot) : std::string();
		}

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

	// Goes with a bone of a skeleton: a weapon in a hand, a helmet, a lamp on a belt. Its transform is written every
	// frame, once the pose is final (BoneAttachmentSystem); its size stays its own
	struct BoneAttachmentComponent {
		uint64_t Target = 0;                      // whose skeleton. 0: the nearest of its parents that has one
		std::string Bone;
		glm::vec3 Offset{ 0.0f };                 // in the space of the bone
		glm::vec3 Rotation{ 0.0f };               // radians
		bool Enabled = true;

		// Where it was put the last time (not serialized): what the editor moves by hand changes the offset
		bool Placed = false;
		glm::mat4 LastBone{ 1.0f }, LastWorld{ 1.0f };
	};
#define LNX_BONE_ATTACHMENT_FIELDS(F) F(Target) F(Bone) F(Offset) F(Rotation) F(Enabled)

	/**
	 * @struct RigComponent
	 * @brief Blender-style rigging on top of the animator's pose: bone constraints, IK, drivers
	 * and custom properties, evaluated every frame after the clip is sampled.
	 *
	 * The armature comes from the model's skeleton (one bone per node). Constraint and driver
	 * targets outside this rig name other entities by UUID.
	 */
	struct RigComponent : Anim::RigSetup {
		bool Enabled = true;
		float FrameRate = 24.0f;    // what drivers see as `frame` per second of animation time

		// A .lurig shared by several entities (path as stored, empty: the setup is only here).
		// When the file changes, its setup replaces this one; Save in the inspector writes it back.
		std::string RigAsset;

		// Bump after changing Bones, Drivers or Properties so the runtime rig is rebuilt
		uint32_t Revision = 0;

		// Runtime (not serialized, not copied)
		std::shared_ptr<Anim::SkeletonRig> Bridge;
		std::shared_ptr<Anim::RigInstance> Instance;
		const void* BuiltFor = nullptr;
		uint32_t BuiltRevision = ~0u;
		std::vector<std::string> Errors;
		std::string EditorBone;                    // bone shown in the inspector
		uint64_t LinkedVersion = 0;                // version of RigAsset copied in (0: none yet)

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
		// (entt moves components when another one is removed: what is running stays with it)
		RigComponent(RigComponent&&) = default;
		RigComponent& operator=(RigComponent&&) = default;
		RigComponent& operator=(const RigComponent& o) {
			if (this == &o) return *this;
			Enabled = o.Enabled; FrameRate = o.FrameRate; RigAsset = o.RigAsset;
			CopySetup(o);
			Revision = o.Revision;
			Bridge.reset(); Instance.reset(); BuiltFor = nullptr; BuiltRevision = ~0u; Errors.clear(); EditorBone.clear();
			LinkedVersion = o.LinkedVersion;
			return *this;
		}
	};


	/**
	 * @struct SkinWeightsComponent
	 * @brief Blender-style vertex groups of a skinned model: any number of bones per vertex, painted
	 * in Weight Paint mode or made automatically. The meshes take the 8 largest of each vertex.
	 *
	 * Starts as a copy of the imported weights. Saved in the scene, compressed.
	 */
	struct SkinWeightsComponent {
		Anim::SkinWeights Weights;
		std::vector<uint8_t> Locked;      // per group: painting and normalizing leave it alone
		int ActiveGroup = 0;              // the one painted (editor state: not saved, so picking a group is no undo step)

		// A new value after every change of Weights: the meshes are updated when it differs
		uint64_t Revision = NewRevision();

		// Runtime (not serialized, not copied)
		const void* AppliedModel = nullptr;
		uint64_t AppliedRevision = 0;
		std::vector<std::string> Errors;
		mutable std::string EncodedCache;            // the weights as saved, for this revision
		mutable uint64_t EncodedRevision = 0;

		static uint64_t NewRevision() { static std::atomic<uint64_t> next{ 1 }; return next.fetch_add(1); }
		void Changed() { Revision = NewRevision(); }
		bool IsLocked(int group) const { return group >= 0 && group < static_cast<int>(Locked.size()) && Locked[group]; }
		std::vector<bool> LockMask() const {
			std::vector<bool> mask(Weights.Groups.size(), false);
			for (size_t g = 0; g < mask.size() && g < Locked.size(); g++) mask[g] = Locked[g] != 0;
			return mask;
		}
		const std::string& Encoded() const {
			if (EncodedRevision != Revision) { EncodedCache = Weights.EncodeWeights(); EncodedRevision = Revision; }
			return EncodedCache;
		}

		SkinWeightsComponent() = default;
		SkinWeightsComponent(const SkinWeightsComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		SkinWeightsComponent(SkinWeightsComponent&&) = default;
		SkinWeightsComponent& operator=(SkinWeightsComponent&&) = default;
		SkinWeightsComponent& operator=(const SkinWeightsComponent& o) {
			if (this == &o) return *this;
			Weights = o.Weights; Locked = o.Locked; ActiveGroup = o.ActiveGroup;
			Revision = NewRevision();
			AppliedModel = nullptr; AppliedRevision = 0; Errors.clear();
			EncodedCache.clear(); EncodedRevision = 0;
			return *this;
		}
	};


	/**
	 * @struct ShapeKeysComponent
	 * @brief Blender's shape keys on the entity's model: the imported shapes (glTF morph targets,
	 * FBX blend shapes) and shapes made in the editor, mixed by value. Values can be animated by
	 * the Animator's action (key_blocks["Name"].value), set by drivers (bone rotations, other
	 * keys) and by scripts / blueprints.
	 */
	struct ShapeKeysComponent {
		std::vector<Anim::ShapeKey> Keys;
		int ActiveKey = 0;                 // editor state (not saved)

		// A new value after changing a key's shape, relative key, group or the key list
		uint64_t Revision = NewRevision();

		// Runtime (not serialized, not copied)
		const void* MixedModel = nullptr;                  // the model the meshes of which show the mix
		uint64_t MixedHash = 0;                            // what they show (values, revision)
		bool Filled = false;                               // the model's shapes were listed
		std::vector<std::string> Errors;

		static uint64_t NewRevision() { static std::atomic<uint64_t> next{ 1 }; return next.fetch_add(1); }
		void Changed() { Revision = NewRevision(); }
		int Find(const std::string& name) const {
			for (size_t i = 0; i < Keys.size(); i++) if (Keys[i].Name == name) return static_cast<int>(i);
			return -1;
		}
		bool SetValue(const std::string& name, float value) {
			const int i = Find(name);
			if (i < 0) return false;
			Keys[static_cast<size_t>(i)].Value = value;
			return true;
		}
		// What it shows this frame (animated, driven or set)
		float GetValue(const std::string& name) const {
			const int i = Find(name);
			return i >= 0 ? Keys[static_cast<size_t>(i)].Shown() : 0.0f;
		}

		ShapeKeysComponent() = default;
		ShapeKeysComponent(const ShapeKeysComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		ShapeKeysComponent(ShapeKeysComponent&&) = default;
		ShapeKeysComponent& operator=(ShapeKeysComponent&&) = default;
		ShapeKeysComponent& operator=(const ShapeKeysComponent& o) {
			if (this == &o) return *this;
			Keys = o.Keys; ActiveKey = o.ActiveKey; Filled = o.Filled;
			Revision = NewRevision();
			MixedModel = nullptr; MixedHash = 0; Errors.clear();   // (the unmixed vertices stay in the meshes)
			return *this;
		}
	};


	/**
	 * @struct ArmatureComponent
	 * @brief A skeleton made in the engine for a model imported without one: Rigify's human
	 * metarig fitted to it, or the bones of another model, edited in Edit Armature mode. Bound to
	 * the mesh by automatic weights (Skin Weights component), then animated like any rigged model.
	 */
	struct ArmatureComponent {
		std::vector<Anim::ArmatureBone> Bones;
		std::string Source;               // what the bones came from ("Human Metarig", a model path)
		int ActiveBone = 0;               // editor state (not saved)

		uint64_t Revision = NewRevision();

		// Runtime
		const void* AppliedModel = nullptr;
		uint64_t AppliedRevision = 0;
		std::string Error;

		static uint64_t NewRevision() { static std::atomic<uint64_t> next{ 1 }; return next.fetch_add(1); }
		void Changed() { Revision = NewRevision(); }

		ArmatureComponent() = default;
		ArmatureComponent(const ArmatureComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		ArmatureComponent(ArmatureComponent&&) = default;
		ArmatureComponent& operator=(ArmatureComponent&&) = default;
		ArmatureComponent& operator=(const ArmatureComponent& o) {
			if (this == &o) return *this;
			Bones = o.Bones; Source = o.Source; ActiveBone = o.ActiveBone;
			Revision = NewRevision();
			AppliedModel = nullptr; AppliedRevision = 0; Error.clear();
			return *this;
		}
	};

}
