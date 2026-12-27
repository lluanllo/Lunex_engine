#include "stpch.h"
#include "FootstepSystem.h"

#include "Animation/Retarget/Humanoid.h"
#include "Audio/AudioEngine.h"
#include "Physics/BodyOwner.h"
#include "Physics/PhysicsCore.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Lunex {

	namespace {
		// What is under a point, not counting the walker itself
		PhysicsWorld::RaycastResult Below(const glm::vec3& from, float depth, Entity walker) {
			PhysicsWorld* world = PhysicsCore::Get().GetWorld();
			return world ? world->RaycastIgnoring(from, from - glm::vec3(0.0f, depth, 0.0f), static_cast<uint32_t>(static_cast<entt::entity>(walker))) : PhysicsWorld::RaycastResult{};
		}

		// A bone in the space of the entity, from the pose of this frame
		glm::vec3 BoneAt(const Skeleton& skeleton, const std::vector<NodeTRS>& pose, int node) {
			glm::mat4 m(1.0f);
			for (int i = node; i >= 0; i = skeleton.Nodes[i].Parent)
				m = glm::translate(glm::mat4(1.0f), pose[i].Translation) * glm::toMat4(pose[i].Rotation) * glm::scale(glm::mat4(1.0f), pose[i].Scale) * m;
			return glm::vec3((skeleton.GlobalInverse * m)[3]);
		}
	}

	std::string FootstepSystem::SurfaceOf(Entity entity) {
		if (entity.HasComponent<MaterialComponent>()) {
			const auto& material = entity.GetComponent<MaterialComponent>();
			if (!material.IsDefaultMaterial()) return material.Instance->GetBaseAsset()->GetSurface();
		}
		if (entity.HasComponent<MeshComponent>())
			for (const auto& material : entity.GetComponent<MeshComponent>().SubmeshMaterials())
				if (material && !material->GetSurface().empty()) return material->GetSurface();
		return {};
	}

	std::string FootstepSystem::SurfaceAt(Entity entity, int triangle) {
		if (!entity) return {};
		if (triangle >= 0 && entity.HasComponent<MeshComponent>() && entity.HasComponent<MeshCollider3DComponent>() && entity.GetComponent<MeshCollider3DComponent>().UseEntityMesh) {
			const auto& mesh = entity.GetComponent<MeshComponent>();
			const bool own = entity.HasComponent<MaterialComponent>() && !entity.GetComponent<MaterialComponent>().IsDefaultMaterial();
			if (mesh.MeshModel && mesh.DrawsSubmeshMaterials(own)) {
				// The collider has the triangles of its submeshes one after another (MeshShapes)
				size_t left = static_cast<size_t>(triangle);
				uint32_t submesh = 0;
				for (const auto& m : mesh.MeshModel->GetMeshes()) {
					const size_t count = m->GetIndices().size() / 3;
					if (left < count) {
						const auto material = mesh.GetSubmeshMaterial(submesh);
						if (material && !material->GetSurface().empty()) return material->GetSurface();
						break;
					}
					left -= count;
					submesh++;
				}
			}
		}
		std::string surface;
		for (int i = 0; i < 3 && entity && surface.empty(); i++) {
			surface = SurfaceOf(entity);
			entity = entity.HasComponent<RelationshipComponent>() && entity.GetComponent<RelationshipComponent>().HasParent()
				? entity.GetScene()->GetEntityByUUID(entity.GetComponent<RelationshipComponent>().ParentID) : Entity{};
		}
		return surface;
	}

	void FootstepSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !IsActiveInMode(mode) || ts <= 0.0f) return;
		Scene* scene = m_Context->OwningScene;
		for (auto e : m_Context->Registry->view<FootstepsComponent, TransformComponent>()) {
			auto& steps = m_Context->Registry->get<FootstepsComponent>(e);
			if (!steps.Sound.empty()) Update(Entity{ e, scene }, steps, ts);
		}
	}

	void FootstepSystem::Update(Entity entity, FootstepsComponent& steps, float dt) {
		auto& run = steps.Run;
		const glm::mat4 world = entity.GetScene()->GetWorldTransform(entity);
		const glm::vec3 at = glm::vec3(world[3]);
		glm::vec3 moved = run.Known ? at - run.Last : glm::vec3(0.0f);
		run.Last = at;
		run.Known = true;
		moved.y = 0.0f;
		float distance = glm::length(moved);
		if (distance / dt > 40.0f) distance = 0.0f;   // teleported
		run.Speed += (distance / dt - run.Speed) * (1.0f - std::exp(-dt * 12.0f));
		run.Since += dt;

		// On the ground: what its character controller says, else something right under it, as close as it usually is
		bool grounded;
		if (entity.HasComponent<CharacterController3DComponent>()) grounded = entity.GetComponent<CharacterController3DComponent>().IsGrounded;
		else {
			const auto hit = Below(at + glm::vec3(0.0f, 0.3f, 0.0f), 3.0f, entity);
			const float gap = hit.Hit ? at.y - hit.HitPoint.y : 1e9f;
			run.Rest = run.Rest == 0.0f ? std::min(gap, 1.2f) : gap < run.Rest ? gap : std::min(gap, run.Rest + 0.2f * dt);
			grounded = gap < run.Rest + 0.25f;
		}
		if (!grounded) {
			run.Airborne += dt;
			run.Feet[0].Reset();
			run.Feet[1].Reset();
			run.Stride.Reset();
			return;
		}
		const float air = std::exchange(run.Airborne, 0.0f);
		if (air > 0.25f && steps.Landing) { Step(entity, steps, at, std::min(0.8f + air * 0.5f, 1.5f)); return; }

		const float loudness = Footsteps::Loudness(run.Speed, steps.LoudSpeed);
		AnimatorComponent* animator = entity.HasComponent<AnimatorComponent>() ? &entity.GetComponent<AnimatorComponent>() : nullptr;
		const Skeleton* skeleton = nullptr;
		if (animator && entity.HasComponent<MeshComponent>())
			if (const auto& model = entity.GetComponent<MeshComponent>().MeshModel) skeleton = model->GetSkeleton().get();
		if (skeleton && (animator->Pose.size() != skeleton->Nodes.size() || skeleton->Nodes.empty())) skeleton = nullptr;
		if (skeleton && run.BonesOf != skeleton) {
			run.BonesOf = skeleton;
			const Anim::HumanoidMap map = Anim::DetectHumanoid(*skeleton);
			run.Bones[0] = map[Anim::HumanBone::LeftFoot];
			run.Bones[1] = map[Anim::HumanBone::RightFoot];
			run.Bones[2] = map[Anim::HumanBone::Hips];
		}
		const bool feet = skeleton && run.Bones[0] >= 0 && run.Bones[1] >= 0 && run.Bones[2] >= 0;

		using From = Footsteps::Source;
		const From from = steps.From;
		if (animator && (from == From::Automatic || from == From::AnimationEvents)) {
			for (const std::string& name : animator->Events) {
				if (!Footsteps::IsStepEvent(name)) continue;
				run.Marked = true;
				Step(entity, steps, at, loudness);
				return;
			}
			// An animation with its steps marked: the feet are not looked at too
			if (from == From::AnimationEvents || run.Marked) return;
		}
		if (feet && (from == From::Automatic || from == From::Feet)) {
			glm::vec3 foot[2];
			for (int i = 0; i < 2; i++) foot[i] = glm::vec3(world * glm::vec4(BoneAt(*skeleton, animator->Pose, run.Bones[i]), 1.0f));
			const float hips = glm::vec3(world * glm::vec4(BoneAt(*skeleton, animator->Pose, run.Bones[2]), 1.0f)).y;
			// The leg is as long as it was at its longest: crouching does not make the steps shorter
			run.Leg = std::max(run.Leg, hips - std::min(foot[0].y, foot[1].y));
			int down = -1;
			for (int i = 0; i < 2; i++) if (run.Feet[i].Update(foot[i].y - at.y, std::max(run.Leg, 0.05f), dt)) down = i;
			if (down >= 0 && run.Since > 0.12f) Step(entity, steps, foot[down], loudness);
			return;
		}
		if ((from == From::Automatic || from == From::Distance) && run.Stride.Update(distance, run.Speed, steps.StepLength)) Step(entity, steps, at, loudness);
	}

	void FootstepSystem::Step(Entity entity, FootstepsComponent& steps, const glm::vec3& at, float loudness) {
		auto& run = steps.Run;
		run.Since = 0.0f;
		run.Steps++;
		run.Surface.clear();
		if (const auto hit = Below(at + glm::vec3(0.0f, 0.4f, 0.0f), 3.0f, entity); hit.HitBody)
			run.Surface = SurfaceAt(Entity{ BodyOwner::Of(hit.HitBody), entity.GetScene() }, hit.Triangle);

		AudioPlayParams params;
		params.Entity = static_cast<uint64_t>(entity.GetUUID());
		params.Position = at;
		params.Volume = steps.Volume * loudness;
		params.Switch = run.Surface;
		const std::filesystem::path file = AudioAsset::Resolve(steps.Sound);
		std::error_code ec;
		const Ref<AudioAsset> asset = file.has_extension() && std::filesystem::exists(file, ec) ? AudioAsset::GetOrLoad(file) : nullptr;
		if (!asset) { AudioEngine::Play(steps.Sound, params); return; }   // an event, or it says what is missing
		// A plain file, or an asset nobody gave a place to: a step is always heard from the foot
		if (!AudioEngine::SpatialOf(*asset).Enabled) {
			AudioSpatial close;
			close.Enabled = true;
			close.MaxDistance = 20.0f;
			params.Spatial = close;
		}
		AudioEngine::Play(asset, params);
	}

}
