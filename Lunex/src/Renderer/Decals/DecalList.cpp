#include "stpch.h"
#include "DecalList.h"

#include "Scene/Camera/CameraData.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/DecalSystem.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::DecalList {

	namespace {
		constexpr float kFadeShare = 0.2f;    // of the view distance, at its end
		constexpr float kFadeAngle = 0.75f;   // of the largest angle: whole up to there

		bool InView(const glm::mat4& world, const ViewFrustum* frustum) {
			if (!frustum) return true;
			const glm::vec3 half = 0.5f * (glm::abs(glm::vec3(world[0])) + glm::abs(glm::vec3(world[1])) + glm::abs(glm::vec3(world[2])));
			const glm::vec3 middle(world[3]);
			return frustum->IntersectsAABB(middle - half, middle + half);
		}
		float SeenFrom(const glm::vec3& eye, const glm::mat4& world, float distance) {
			if (distance <= 0.0f) return 1.0f;
			const float away = glm::distance(eye, glm::vec3(world[3]));
			return glm::clamp((distance - away) / (distance * kFadeShare), 0.0f, 1.0f);
		}
		void SetAngle(DecalDraw& d, float degrees) {
			const float most = glm::radians(glm::clamp(degrees, 1.0f, 180.0f));
			d.MaxAngle = std::cos(most);
			d.FadeAngle = std::cos(most * kFadeAngle);
		}
	}

	bool MovesAround(Scene& scene, entt::entity entity) {
		for (Entity e{ entity, &scene }; e; e = scene.GetParent(e)) {
			if (e.HasComponent<Rigidbody3DComponent>()) return e.GetComponent<Rigidbody3DComponent>().Type != Rigidbody3DComponent::BodyType::Static;
			if (e.HasComponent<CharacterController3DComponent>() || e.HasComponent<SoftBodyComponent>() || e.HasComponent<ClothComponent>() || e.HasComponent<RagdollComponent>()) return true;
			if (e.HasComponent<AnimatorComponent>() || e.HasComponent<BoneAttachmentComponent>()) return true;
		}
		return false;
	}

	std::vector<DecalDraw> Gather(Scene& scene, const glm::vec3& eye, const ViewFrustum* frustum) {
		std::vector<DecalDraw> list;
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, DecalComponent>()) {
			if (scene.IsHidden(id)) continue;
			Entity e{ id, &scene };
			const auto& c = e.GetComponent<DecalComponent>();
			DecalDraw d;
			d.World = scene.GetWorldTransform(e);
			d.Tint = c.Tint;
			d.Tint.a *= SeenFrom(eye, d.World, c.ViewDistance);
			if (d.Tint.a <= 0.0f || std::abs(glm::determinant(glm::mat3(d.World))) < 1e-9f || !InView(d.World, frustum)) continue;
			if (c.On == DecalComponent::DecalOn::Parent) {
				const Entity parent = scene.GetParent(e);
				if (!parent) continue;
				d.Receiver = static_cast<int>(static_cast<entt::entity>(parent));
			}
			d.OnlyStill = c.On == DecalComponent::DecalOn::Still;
			d.Material = c.RuntimeMaterial;
			d.Entity = static_cast<int>(id);
			d.Color = c.PaintsColor; d.Normal = c.PaintsNormal; d.Surface = c.PaintsSurface;
			SetAngle(d, c.MaxAngle);
			d.SoftDepth = glm::clamp(c.SoftDepth, 0.0f, 1.0f);
			d.Order = c.Order;
			list.push_back(std::move(d));
		}
		if (const DecalSystem* const system = scene.GetSystem<DecalSystem>())
			for (const DecalSystem::Mark& mark : system->GetMarks()) {
				DecalDraw d;
				const float opacity = mark.Opacity();
				if (opacity <= 0.0f || !system->WorldOf(mark, d.World) || !InView(d.World, frustum)) continue;
				d.Tint = mark.Tint;
				d.Tint.a *= opacity;
				d.Material = mark.Material;
				if (mark.On != entt::null) { d.Entity = static_cast<int>(mark.On); d.Receiver = d.Entity; }
				else d.OnlyStill = true;
				SetAngle(d, 75.0f);
				d.Order = mark.Order;
				list.push_back(std::move(d));
			}
		// (the older ones under the newer ones of the same order)
		std::stable_sort(list.begin(), list.end(), [](const DecalDraw& a, const DecalDraw& b) { return a.Order < b.Order; });
		return list;
	}

}
