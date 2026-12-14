#pragma once

/**
 * @file PoseSession.h
 * @brief Blender's Pose Mode on a skinned model: the bones of its skeleton are selected and
 * posed in the viewport, and keyed into the action the Animator plays.
 *
 * The pose shown is the Animator's clip at the current time with the manual changes on top
 * (Blender keeps a posed bone where it was put until the frame changes). Keying (I) writes
 * the selected bones into the clip at the current frame; an imported clip first becomes an
 * action (.luaction) next to it, as Blender would work on an action, never on the FBX.
 */

#include "Scene/Entity.h"
#include "Resources/Animation/Animation.h"

#include <glm/glm.hpp>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Lunex {

	struct AnimatorComponent;
	class ActionAsset;
	class Model;
	namespace Anim { class SkeletonRig; }

	namespace KeyChannel {
		enum : int { Location = 1, Rotation = 2, Scale = 4, All = 7 };
	}

	// The manual pose: node local transforms that replace the clip's (kept under undo)
	struct PoseEdits {
		std::map<int, NodeTRS> Nodes;
		std::string ToText() const;
		void FromText(const std::string& text);
	};

	class PoseSession {
	public:
		static PoseSession& Get();

		// An entity whose skeleton can be posed: a skinned model with an Animator
		static bool CanPose(Entity entity);

		void Begin(Entity entity);
		void End();
		bool IsActive() const { return static_cast<bool>(m_Entity); }
		Entity GetEntity() const { return m_Entity; }

		// Every editor frame in Pose mode: the shown pose (clip at the time + manual changes)
		void Update();

		// ---- Bones (skeleton nodes that skin the mesh) ----
		const std::vector<int>& GetBones() const { return m_Bones; }
		int ParentBone(int node) const;                  // nearest ancestor that is a bone (-1: none)
		float BoneLength(int node) const;                // in model units
		glm::mat4 NodeWorld(int node) const;             // world matrix of the node as shown
		std::string BoneName(int node) const;
		bool HasPose() const;                            // the Animator has shown the pose (its matrices are there)

		// ---- Selection ----
		const std::set<int>& GetSelected() const { return m_Selected; }
		int GetActiveBone() const { return m_Active; }
		bool IsSelected(int node) const { return m_Selected.count(node) != 0; }
		void Select(int node, bool extend, bool toggle);
		void SelectAll();
		void DeselectAll();
		void SelectHierarchy(bool children);             // ] / [ : children or parent of the active bone

		// ---- Posing ----
		// Gizmo drags: the selected bones (not those under another selected one) start, move, end
		void BeginTransform();
		void ApplyTransform(const glm::mat4& startWorld, const glm::mat4& currentWorld);
		void EndTransform(bool keep = true);   // keep false: the drag was cancelled (no auto key)
		bool IsTransforming() const { return m_Transforming; }
		// Alt+G / Alt+R / Alt+S: the selected bones back to their rest location / rotation / scale
		void ClearTransforms(int channels);
		// Drops the manual changes: the clip's pose again
		void ResetPose();
		bool HasManualPose() const { return !m_Edits->Nodes.empty(); }
		std::string SaveManualPose() const { return m_Edits->ToText(); }
		void RestoreManualPose(const std::string& text) { m_Edits->FromText(text); }

		// ---- Time ----
		float GetTime() const;
		void SetTime(float seconds);
		float GetDuration() const;
		float GetFrameRate() const;
		bool IsPlaying() const;
		void SetPlaying(bool playing);
		std::string GetClipName() const;

		// ---- Keys ----
		// I: keys of the selected bones (all bones with none selected) at the current frame
		bool InsertKeys(int channels);
		// Alt+I: removes their keys at the current frame
		bool DeleteKeys();
		// Frames (in seconds) where the selected bones have keys, for the timeline
		std::vector<float> GetKeyTimes() const;
		bool AutoKey = false;

		const std::string& GetMessage() const { return m_Message; }

	private:
		PoseSession();
		AnimatorComponent* Animator() const;
		const Model* GetModel() const;
		const Skeleton* GetSkeleton() const;
		Ref<ActionAsset> CurrentAction() const;          // the clip being played, when it is an action
		Ref<ActionAsset> EditableAction();               // converts / creates it when needed
		void BuildBones();
		void TrackUndo();

		Entity m_Entity;
		const Skeleton* m_Skeleton = nullptr;
		std::shared_ptr<Anim::SkeletonRig> m_Rig;
		std::vector<int> m_Bones;
		std::vector<int> m_ParentBone;                   // per node
		std::vector<float> m_Length;                     // per node
		std::set<int> m_Selected;
		int m_Active = -1;
		std::shared_ptr<PoseEdits> m_Edits;
		std::vector<NodeTRS> m_Shown;                    // the pose given to the Animator this frame

		bool m_Transforming = false;
		std::vector<std::pair<int, glm::mat4>> m_TransformStart;   // bone, world matrix at the start
		float m_LastTime = -1.0f;
		int m_LastClip = -1;
		bool m_WasPreviewing = false;
		std::string m_Message;
	};

}
