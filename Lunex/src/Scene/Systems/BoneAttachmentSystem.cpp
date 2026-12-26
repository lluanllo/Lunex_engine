#include "stpch.h"
#include "BoneAttachmentSystem.h"

#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		const Skeleton* SkeletonOf(Entity entity) {
			if (!entity || !entity.HasComponent<MeshComponent>()) return nullptr;
			const auto& mesh = entity.GetComponent<MeshComponent>();
			return mesh.MeshModel ? mesh.MeshModel->GetSkeleton().get() : nullptr;
		}

		// Only where it is and how it is turned
		glm::mat4 Rigid(const glm::mat4& m) {
			glm::mat4 out(1.0f);
			for (int c = 0; c < 3; c++) {
				const float l = glm::length(glm::vec3(m[c]));
				if (l > 1e-8f) out[c] = glm::vec4(glm::vec3(m[c]) / l, 0.0f);
			}
			out[3] = glm::vec4(glm::vec3(m[3]), 1.0f);
			return out;
		}

		bool Same(const glm::mat4& a, const glm::mat4& b) {
			for (int c = 0; c < 4; c++)
				for (int r = 0; r < 4; r++) if (std::abs(a[c][r] - b[c][r]) > 1e-4f) return false;
			return true;
		}
	}

	Entity BoneAttachmentSystem::TargetOf(Entity entity, const BoneAttachmentComponent& attachment) {
		Scene* scene = entity.GetScene();
		if (attachment.Target) return scene->GetEntityByUUID(attachment.Target);
		for (Entity parent = scene->GetParent(entity); parent; parent = scene->GetParent(parent))
			if (SkeletonOf(parent)) return parent;
		return {};
	}

	bool BoneAttachmentSystem::BoneInWorld(Entity target, const std::string& bone, glm::mat4& out) {
		const Skeleton* skeleton = SkeletonOf(target);
		if (!skeleton) return false;
		const auto it = skeleton->NodeIndexByName.find(bone);
		if (it == skeleton->NodeIndexByName.end()) return false;
		const size_t node = static_cast<size_t>(it->second);
		glm::mat4 model(1.0f);
		const auto* animator = target.HasComponent<AnimatorComponent>() ? &target.GetComponent<AnimatorComponent>() : nullptr;
		if (animator && node < animator->NodeTransforms.size()) model = animator->NodeTransforms[node];
		else {
			for (int i = it->second; i >= 0; i = skeleton->Nodes[i].Parent) model = skeleton->Nodes[i].LocalBindTransform * model;
			model = skeleton->GlobalInverse * model;
		}
		out = Rigid(target.GetScene()->GetWorldTransform(target) * model);
		return true;
	}

	std::vector<std::string> BoneAttachmentSystem::BonesOf(Entity target) {
		std::vector<std::string> names;
		if (const Skeleton* skeleton = SkeletonOf(target))
			for (const auto& node : skeleton->Nodes) names.push_back(node.Name);
		return names;
	}

	bool BoneAttachmentSystem::KeepPlace(Entity entity) {
		if (!entity || !entity.HasComponent<BoneAttachmentComponent>()) return false;
		auto& attachment = entity.GetComponent<BoneAttachmentComponent>();
		glm::mat4 bone;
		if (!BoneInWorld(TargetOf(entity, attachment), attachment.Bone, bone)) return false;
		const glm::mat4 local = glm::inverse(bone) * Rigid(entity.GetScene()->GetWorldTransform(entity));
		attachment.Offset = glm::vec3(local[3]);
		attachment.Rotation = glm::eulerAngles(glm::normalize(glm::quat_cast(glm::mat3(local))));
		return true;
	}

	void BoneAttachmentSystem::OnUpdate(Timestep, SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !m_Context->OwningScene) return;
		m_Placed.clear();
		for (auto e : m_Context->Registry->view<BoneAttachmentComponent, TransformComponent>()) Place(e, mode == SceneMode::Edit, 0);
	}

	void BoneAttachmentSystem::Place(entt::entity e, bool editing, int depth) {
		if (depth > 8 || std::find(m_Placed.begin(), m_Placed.end(), e) != m_Placed.end()) return;
		m_Placed.push_back(e);
		auto& registry = *m_Context->Registry;
		auto& attachment = registry.get<BoneAttachmentComponent>(e);
		if (!attachment.Enabled || attachment.Bone.empty()) { attachment.Placed = false; return; }

		Scene* scene = m_Context->OwningScene;
		Entity entity{ e, scene };
		Entity target = TargetOf(entity, attachment);
		// What it goes with may go with something else: that one first
		if (target && target != entity && registry.all_of<BoneAttachmentComponent, TransformComponent>(static_cast<entt::entity>(target)))
			Place(static_cast<entt::entity>(target), editing, depth + 1);
		glm::mat4 bone;
		if (!target || target == entity || !BoneInWorld(target, attachment.Bone, bone)) { attachment.Placed = false; return; }

		const glm::mat4 now = scene->GetWorldTransform(entity);
		// Moved by hand in the editor (gizmo, inspector, undo): that is its new place in the bone. While the bone stays
		// still; else both would fight
		if (editing && attachment.Placed && Same(bone, attachment.LastBone) && !Same(now, attachment.LastWorld)) KeepPlace(entity);

		glm::mat4 world = bone * glm::translate(glm::mat4(1.0f), attachment.Offset) * glm::toMat4(glm::quat(attachment.Rotation));
		const glm::vec3 size = entity.GetComponent<TransformComponent>().Scale;
		for (int c = 0; c < 3; c++) world[c] *= glm::length(glm::vec3(now[c])) * (size[c] < 0.0f ? -1.0f : 1.0f);   // it keeps its size
		if (!Same(world, now)) {
			scene->SetWorldTransform(entity, world);
			// Its own, to the last digit: taken out of the matrix again it would drift, frame after frame
			glm::vec3& after = entity.GetComponent<TransformComponent>().Scale;
			if (glm::length(after - size) <= 1e-3f * glm::length(size)) after = size;
		}
		attachment.LastBone = bone;
		attachment.LastWorld = scene->GetWorldTransform(entity);
		attachment.Placed = true;
	}

}
