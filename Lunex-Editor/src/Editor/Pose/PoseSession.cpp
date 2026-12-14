#include "stpch.h"
#include "PoseSession.h"

#include "Animation/Rig/ClipBake.h"
#include "Animation/Rig/SkeletonRig.h"
#include "Assets/Animation/ActionAsset.h"
#include "Editor/Undo/UndoHistory.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/AnimatorClips.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <sstream>

namespace Lunex {

	namespace {
		glm::mat4 ToMatrix(const NodeTRS& t) {
			return glm::translate(glm::mat4(1.0f), t.Translation) * glm::toMat4(t.Rotation) * glm::scale(glm::mat4(1.0f), t.Scale);
		}

		NodeTRS FromMatrix(const glm::mat4& m) {
			NodeTRS t;
			glm::vec3 skew;
			glm::vec4 perspective;
			glm::decompose(m, t.Scale, t.Rotation, t.Translation, skew, perspective);
			t.Rotation = glm::normalize(t.Rotation);
			return t;
		}

		const char* kPaths[3] = { "location", "rotation_quaternion", "scale" };
	}

	// ============================================================================
	// MANUAL POSE (undo text)
	// ============================================================================

	std::string PoseEdits::ToText() const {
		std::ostringstream out;
		out.precision(9);
		for (const auto& [node, t] : Nodes)
			out << node << ' ' << t.Translation.x << ' ' << t.Translation.y << ' ' << t.Translation.z << ' '
				<< t.Rotation.w << ' ' << t.Rotation.x << ' ' << t.Rotation.y << ' ' << t.Rotation.z << ' '
				<< t.Scale.x << ' ' << t.Scale.y << ' ' << t.Scale.z << '\n';
		return out.str();
	}

	void PoseEdits::FromText(const std::string& text) {
		Nodes.clear();
		std::istringstream in(text);
		int node;
		NodeTRS t;
		while (in >> node >> t.Translation.x >> t.Translation.y >> t.Translation.z >> t.Rotation.w >> t.Rotation.x >> t.Rotation.y
			>> t.Rotation.z >> t.Scale.x >> t.Scale.y >> t.Scale.z)
			Nodes[node] = t;
	}

	// ============================================================================
	// SESSION
	// ============================================================================

	PoseSession& PoseSession::Get() {
		static PoseSession session;
		return session;
	}

	PoseSession::PoseSession() : m_Edits(std::make_shared<PoseEdits>()) {}

	bool PoseSession::CanPose(Entity entity) {
		if (!entity || !entity.HasComponent<MeshComponent>() || !entity.HasComponent<AnimatorComponent>()) return false;
		const auto& mesh = entity.GetComponent<MeshComponent>();
		return mesh.MeshModel && mesh.MeshModel->IsSkinned() && mesh.MeshModel->GetSkeleton();
	}

	AnimatorComponent* PoseSession::Animator() const {
		Entity e = m_Entity;   // Entity's lookups are not const
		return e && e.HasComponent<AnimatorComponent>() ? &e.GetComponent<AnimatorComponent>() : nullptr;
	}

	const Model* PoseSession::GetModel() const {
		Entity e = m_Entity;
		return e && e.HasComponent<MeshComponent>() ? e.GetComponent<MeshComponent>().MeshModel.get() : nullptr;
	}

	const Skeleton* PoseSession::GetSkeleton() const {
		const Model* model = GetModel();
		return model && model->GetSkeleton() ? model->GetSkeleton().get() : nullptr;
	}

	void PoseSession::Begin(Entity entity) {
		End();
		if (!CanPose(entity)) return;
		m_Entity = entity;
		AnimatorComponent& animator = *Animator();
		animator.EditorPoseMode = true;
		m_WasPreviewing = animator.PreviewInEditor;
		animator.PreviewInEditor = false;   // posing happens on a still frame
		m_Edits->Nodes.clear();
		m_LastTime = -1.0f;
		m_LastClip = animator.ClipIndex;
		BuildBones();
		m_Message.clear();
	}

	void PoseSession::End() {
		if (m_Transforming) EndTransform();
		if (m_Entity && m_Entity.GetScene() && m_Entity.GetScene()->IsEntityValid(m_Entity)) {
			if (AnimatorComponent* animator = Animator()) {
				animator->EditorPoseMode = false;
				animator->UseEditPose = false;
				animator->EditPose.clear();
				animator->PreviewInEditor = m_WasPreviewing;
			}
		}
		m_Entity = {};
		m_Skeleton = nullptr;
		m_Rig.reset();
		m_Bones.clear();
		m_Selected.clear();
		m_Active = -1;
		m_Edits = std::make_shared<PoseEdits>();   // a new document: the old one leaves the undo history
		m_Shown.clear();
	}

	void PoseSession::BuildBones() {
		m_Skeleton = GetSkeleton();
		m_Bones.clear();
		m_ParentBone.clear();
		m_Length.clear();
		m_Rig.reset();
		if (!m_Skeleton) return;
		const auto& nodes = m_Skeleton->Nodes;
		const int count = int(nodes.size());
		m_Rig = Anim::SkeletonRig::Build(*m_Skeleton);

		// Bind pose in model space (parents come first)
		std::vector<glm::mat4> bind(count);
		for (int i = 0; i < count; i++) {
			const int parent = nodes[i].Parent;
			bind[i] = (parent >= 0 ? bind[parent] : glm::mat4(1.0f)) * nodes[i].LocalBindTransform;
		}

		m_ParentBone.assign(count, -1);
		m_Length.assign(count, 0.0f);
		for (int i = 0; i < count; i++) {
			if (nodes[i].BoneIndex < 0) continue;
			m_Bones.push_back(i);
			int parent = nodes[i].Parent;
			while (parent >= 0 && nodes[parent].BoneIndex < 0) parent = nodes[parent].Parent;
			m_ParentBone[i] = parent;
		}
		// Length: to the child bone furthest along the bone's own Y axis (Blender bones point along Y)
		for (int child : m_Bones) {
			const int parent = m_ParentBone[child];
			if (parent < 0) continue;
			const glm::vec3 local = glm::vec3(glm::inverse(bind[parent]) * bind[child][3]);
			if (local.y > m_Length[parent]) m_Length[parent] = local.y;
		}
		// Ends of chains: a part of their parent's
		for (int node : m_Bones) {
			if (m_Length[node] > 0.0f) continue;
			const int parent = m_ParentBone[node];
			m_Length[node] = parent >= 0 && m_Length[parent] > 0.0f ? m_Length[parent] * 0.6f : 1.0f;
		}
	}

	int PoseSession::ParentBone(int node) const { return node >= 0 && node < int(m_ParentBone.size()) ? m_ParentBone[node] : -1; }
	float PoseSession::BoneLength(int node) const { return node >= 0 && node < int(m_Length.size()) ? m_Length[node] : 0.0f; }

	bool PoseSession::HasPose() const {
		const AnimatorComponent* animator = Animator();
		return animator && m_Skeleton && animator->NodeTransforms.size() == m_Skeleton->Nodes.size();
	}

	glm::mat4 PoseSession::NodeWorld(int node) const {
		const AnimatorComponent* animator = Animator();
		if (!animator || node < 0 || node >= int(animator->NodeTransforms.size())) return glm::mat4(1.0f);
		Entity e = m_Entity;
		return e.GetScene()->GetWorldTransform(e) * animator->NodeTransforms[node];
	}

	std::string PoseSession::BoneName(int node) const {
		return m_Skeleton && node >= 0 && node < int(m_Skeleton->Nodes.size()) ? m_Skeleton->Nodes[node].Name : std::string();
	}

	void PoseSession::Update() {
		if (!m_Entity) return;
		if (!m_Entity.GetScene() || !m_Entity.GetScene()->IsEntityValid(m_Entity) || !CanPose(m_Entity)) { End(); return; }
		AnimatorComponent& animator = *Animator();
		if (GetSkeleton() != m_Skeleton) { BuildBones(); m_Selected.clear(); m_Active = -1; }
		animator.EditorPoseMode = true;

		// Another frame or another clip: the clip's pose again (as Blender re-evaluates on a frame change)
		if (!m_Transforming && m_LastTime >= 0.0f && (animator.ClipIndex != m_LastClip || std::abs(animator.Time - m_LastTime) > 1e-5f))
			m_Edits->Nodes.clear();
		m_LastTime = animator.Time;
		m_LastClip = animator.ClipIndex;

		const AnimatorClip clip = AnimatorClips::Resolve(*GetModel(), animator, animator.ClipIndex);
		clip.Sample(*m_Skeleton, animator.Time, animator.Loop, m_Shown);
		for (const auto& [node, trs] : m_Edits->Nodes)
			if (node >= 0 && node < int(m_Shown.size())) m_Shown[node] = trs;
		animator.EditPose = m_Shown;
		animator.UseEditPose = true;
		TrackUndo();
	}

	void PoseSession::TrackUndo() {
		UndoHistory::Get().TrackDocument<PoseEdits>(m_Edits, "Pose",
			[](const PoseEdits& e) { return e.ToText(); },
			[](PoseEdits& e, const std::string& state) { e.FromText(state); },
			nullptr);
		if (Ref<ActionAsset> action = CurrentAction()) {
			AnimatorComponent& animator = *Animator();
			const int modelClips = int(GetModel()->GetAnimations().size());
			const std::filesystem::path file = Project::ResolveAssetPath(animator.AnimationAssets[animator.ClipIndex - modelClips]);
			std::weak_ptr<ActionAsset> weak = action;
			UndoHistory::Get().TrackDocument<ActionAsset>(action, "Action: " + action->Data.Name,
				[](const ActionAsset& a) { return a.ToText(); },
				[](ActionAsset& a, const std::string& state) { a.FromText(state); a.MarkEdited(); },
				[weak, file] { if (auto a = weak.lock()) a->SaveToFile(file); });
		}
	}

	// ============================================================================
	// SELECTION
	// ============================================================================

	void PoseSession::Select(int node, bool extend, bool) {
		if (node < 0) {
			if (!extend) DeselectAll();
			return;
		}
		if (!extend) {
			m_Selected = { node };
			m_Active = node;
			return;
		}
		// Shift: add; on the active bone, remove it; on another selected bone, make it the active one
		if (IsSelected(node) && node == m_Active) { m_Selected.erase(node); m_Active = -1; }
		else { m_Selected.insert(node); m_Active = node; }
	}

	void PoseSession::SelectAll() {
		m_Selected = std::set<int>(m_Bones.begin(), m_Bones.end());
		if (m_Active < 0 && !m_Bones.empty()) m_Active = m_Bones.front();
	}

	void PoseSession::DeselectAll() { m_Selected.clear(); m_Active = -1; }

	void PoseSession::SelectHierarchy(bool children) {
		if (m_Active < 0) return;
		if (!children) {
			const int parent = ParentBone(m_Active);
			if (parent >= 0) { m_Selected = { parent }; m_Active = parent; }
			return;
		}
		for (int node : m_Bones) if (ParentBone(node) == m_Active) { m_Selected = { node }; m_Active = node; return; }
	}

	// ============================================================================
	// POSING
	// ============================================================================

	void PoseSession::BeginTransform() {
		m_TransformStart.clear();
		for (int node : m_Selected) {
			// Bones under another selected bone follow it
			bool under = false;
			for (int p = ParentBone(node); p >= 0 && !under; p = ParentBone(p)) under = IsSelected(p);
			if (!under) m_TransformStart.push_back({ node, NodeWorld(node) });
		}
		m_Transforming = !m_TransformStart.empty();
	}

	void PoseSession::ApplyTransform(const glm::mat4& startWorld, const glm::mat4& currentWorld) {
		if (!m_Transforming || !m_Skeleton) return;
		const AnimatorComponent& animator = *Animator();
		const glm::mat4 invEntity = glm::inverse(m_Entity.GetScene()->GetWorldTransform(m_Entity));
		const glm::mat3 linear = glm::mat3(currentWorld) * glm::inverse(glm::mat3(startWorld));
		const glm::vec3 move = glm::vec3(currentWorld[3]) - glm::vec3(startWorld[3]);
		for (const auto& [node, start] : m_TransformStart) {
			// Each bone turns and scales about its own head
			const glm::vec3 head = glm::vec3(start[3]);
			const glm::mat4 world = glm::translate(glm::mat4(1.0f), head + move) * glm::mat4(linear) * glm::translate(glm::mat4(1.0f), -head) * start;
			const int parent = m_Skeleton->Nodes[node].Parent;
			const glm::mat4 parentModel = parent >= 0 && parent < int(animator.NodeTransforms.size())
				? animator.NodeTransforms[parent] : m_Skeleton->GlobalInverse;
			m_Edits->Nodes[node] = FromMatrix(glm::inverse(parentModel) * invEntity * world);
		}
	}

	void PoseSession::EndTransform(bool keep) {
		const bool was = m_Transforming;
		m_Transforming = false;
		m_TransformStart.clear();
		if (keep && was && AutoKey) InsertKeys(KeyChannel::All);
	}

	void PoseSession::ClearTransforms(int channels) {
		if (!m_Skeleton || m_Shown.size() != m_Skeleton->Nodes.size()) return;
		for (int node : m_Selected) {
			const NodeTRS rest = FromMatrix(m_Skeleton->Nodes[node].LocalBindTransform);
			NodeTRS t = m_Shown[node];
			if (channels & KeyChannel::Location) t.Translation = rest.Translation;
			if (channels & KeyChannel::Rotation) t.Rotation = rest.Rotation;
			if (channels & KeyChannel::Scale) t.Scale = rest.Scale;
			m_Edits->Nodes[node] = t;
		}
		if (AutoKey && !m_Selected.empty()) InsertKeys(channels);
	}

	void PoseSession::ResetPose() { m_Edits->Nodes.clear(); }

	// ============================================================================
	// TIME
	// ============================================================================

	float PoseSession::GetTime() const { const AnimatorComponent* a = Animator(); return a ? a->Time : 0.0f; }

	void PoseSession::SetTime(float seconds) {
		if (AnimatorComponent* a = Animator()) a->Time = std::max(0.0f, seconds);
	}

	float PoseSession::GetDuration() const {
		const AnimatorComponent* a = Animator();
		if (!a || !GetModel()) return 0.0f;
		return AnimatorClips::Resolve(*GetModel(), *a, a->ClipIndex).Duration;
	}

	float PoseSession::GetFrameRate() const {
		Ref<ActionAsset> action = CurrentAction();
		return action && action->FrameRate > 0.0f ? action->FrameRate : 30.0f;
	}

	bool PoseSession::IsPlaying() const { const AnimatorComponent* a = Animator(); return a && a->PreviewInEditor; }
	void PoseSession::SetPlaying(bool playing) { if (AnimatorComponent* a = Animator()) a->PreviewInEditor = playing; }

	std::string PoseSession::GetClipName() const {
		const AnimatorComponent* a = Animator();
		if (!a || !GetModel()) return {};
		const AnimatorClip clip = AnimatorClips::Resolve(*GetModel(), *a, a->ClipIndex);
		return clip ? clip.Name + (clip.Action ? " (action)" : " (imported)") : std::string("(no clip)");
	}

	// ============================================================================
	// KEYS
	// ============================================================================

	Ref<ActionAsset> PoseSession::CurrentAction() const {
		const AnimatorComponent* a = Animator();
		if (!a || !GetModel()) return nullptr;
		return AnimatorClips::Resolve(*GetModel(), *a, a->ClipIndex).Action;
	}

	Ref<ActionAsset> PoseSession::EditableAction() {
		AnimatorComponent* animator = Animator();
		if (!animator) return nullptr;
		if (Ref<ActionAsset> action = CurrentAction()) return action;
		const auto& mesh = m_Entity.GetComponent<MeshComponent>();
		const std::string stem = mesh.FilePath.empty() ? std::string("Model") : std::filesystem::path(mesh.FilePath).stem().string();
		Ref<ActionAsset> action;
		std::filesystem::path file;
		const int index = AnimatorClips::EditableAction(*GetModel(), *animator, animator->ClipIndex, stem, action, file);
		if (index < 0) { m_Message = "Could not write the action file"; return nullptr; }
		animator->ClipIndex = index;
		m_LastClip = index;   // the same pose: the manual changes stay
		m_Message = "Keying into " + AnimatorClips::StoredPath(file);
		LNX_LOG_INFO("Pose Mode: {0}", m_Message);
		return action;
	}

	bool PoseSession::InsertKeys(int channels) {
		if (!m_Skeleton || !m_Rig || m_Shown.size() != m_Skeleton->Nodes.size()) return false;
		Ref<ActionAsset> action = EditableAction();
		if (!action) return false;
		AnimatorComponent& animator = *Animator();

		Anim::Pose pose;
		m_Rig->PoseFromNodes(*m_Skeleton, m_Shown, pose);
		const float frame = std::round(action->FrameAt(animator.Time, animator.Loop));
		const auto& bones = m_Rig->GetArmature()->Bones;
		const std::vector<int> nodes = m_Selected.empty() ? m_Bones : std::vector<int>(m_Selected.begin(), m_Selected.end());

		int keyed = 0;
		for (int node : nodes) {
			const int bone = m_Rig->BoneOfNode(node);
			if (bone < 0) continue;
			const std::string& name = bones[bone].Name;
			const Anim::PoseChannel& ch = pose.Channels[bone];
			if (channels & KeyChannel::Location)
				for (int i = 0; i < 3; i++) action->Data.FindOrAdd(Anim::BonePath(name, kPaths[0]), i, name).InsertKey(frame, ch.Location[i]);
			if (channels & KeyChannel::Rotation) {
				// The shorter way from the rotation the curves give there
				Anim::Quat q = ch.Rotation, there(1.0f, 0.0f, 0.0f, 0.0f);
				for (int i = 0; i < 4; i++)
					if (const Anim::FCurve* fc = action->Data.Find(Anim::BonePath(name, kPaths[1]), i); fc && !fc->Keys.empty()) there[i] = fc->Evaluate(frame);
				if (glm::dot(q, there) < 0.0f) q = -q;
				for (int i = 0; i < 4; i++) action->Data.FindOrAdd(Anim::BonePath(name, kPaths[1]), i, name).InsertKey(frame, q[i]);
			}
			if (channels & KeyChannel::Scale)
				for (int i = 0; i < 3; i++) action->Data.FindOrAdd(Anim::BonePath(name, kPaths[2]), i, name).InsertKey(frame, ch.Scale[i]);
			keyed++;
		}
		for (Anim::FCurve& fc : action->Data.Curves) fc.RecalculateHandles();
		if (action->Data.ManualFrameRange) {
			action->Data.FrameRange.x = std::min(action->Data.FrameRange.x, frame);
			action->Data.FrameRange.y = std::max(action->Data.FrameRange.y, frame);
		}
		action->MarkEdited();

		const int modelClips = int(GetModel()->GetAnimations().size());
		const std::filesystem::path file = Project::ResolveAssetPath(animator.AnimationAssets[animator.ClipIndex - modelClips]);
		action->SaveToFile(file);
		m_LastTime = animator.Time;
		m_Message = "Keyed " + std::to_string(keyed) + " bone" + (keyed == 1 ? "" : "s") + " at frame " + std::to_string(int(frame));
		return keyed > 0;
	}

	bool PoseSession::DeleteKeys() {
		Ref<ActionAsset> action = CurrentAction();
		if (!action || !m_Rig) return false;
		AnimatorComponent& animator = *Animator();
		const float frame = std::round(action->FrameAt(animator.Time, animator.Loop));
		const auto& bones = m_Rig->GetArmature()->Bones;
		int removed = 0;
		for (int node : m_Selected) {
			const int bone = m_Rig->BoneOfNode(node);
			if (bone < 0) continue;
			for (const char* path : kPaths)
				for (int i = 0; i < 4; i++) {
					Anim::FCurve* fc = action->Data.Find(Anim::BonePath(bones[bone].Name, path), i);
					if (!fc) continue;
					const size_t before = fc->Keys.size();
					fc->Keys.erase(std::remove_if(fc->Keys.begin(), fc->Keys.end(), [frame](const Anim::Keyframe& k) { return std::abs(k.Co.x - frame) < 0.5f; }), fc->Keys.end());
					if (fc->Keys.size() != before) { removed += int(before - fc->Keys.size()); fc->RecalculateHandles(); }
				}
		}
		if (removed == 0) { m_Message = "No keys at this frame"; return false; }
		action->MarkEdited();
		const int modelClips = int(GetModel()->GetAnimations().size());
		action->SaveToFile(Project::ResolveAssetPath(animator.AnimationAssets[animator.ClipIndex - modelClips]));
		m_Edits->Nodes.clear();
		m_Message = "Removed " + std::to_string(removed) + " keys at frame " + std::to_string(int(frame));
		return true;
	}

	std::vector<float> PoseSession::GetKeyTimes() const {
		std::vector<float> times;
		Ref<ActionAsset> action = CurrentAction();
		if (!action || !m_Rig || action->FrameRate <= 0.0f) return times;
		const float start = action->Data.Range().x;
		const auto& bones = m_Rig->GetArmature()->Bones;
		std::vector<float> frames;
		for (int node : m_Selected) {
			const int bone = m_Rig->BoneOfNode(node);
			if (bone < 0) continue;
			for (const char* path : kPaths)
				for (int i = 0; i < 4; i++)
					if (const Anim::FCurve* fc = action->Data.Find(Anim::BonePath(bones[bone].Name, path), i))
						for (const Anim::Keyframe& k : fc->Keys) frames.push_back(k.Co.x);
		}
		std::sort(frames.begin(), frames.end());
		frames.erase(std::unique(frames.begin(), frames.end(), [](float a, float b) { return std::abs(a - b) < 0.5f; }), frames.end());
		for (float f : frames) times.push_back((f - start) / action->FrameRate);
		return times;
	}

}
