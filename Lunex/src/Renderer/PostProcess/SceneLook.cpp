#include "stpch.h"
#include "SceneLook.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>

namespace Lunex {

	PostProcessConfig LookFrom(Scene& scene, const glm::vec3& eye) {
		PostProcessConfig look = PostProcessRenderer::GetConfig();
		struct Here { const PostProcessZoneComponent* Zone; float Weight; };
		std::vector<Here> zones;
		for (const auto id : scene.GetAllEntitiesWith<PostProcessZoneComponent>()) {
			Entity entity{ id, &scene };
			const auto& zone = entity.GetComponent<PostProcessZoneComponent>();
			if (!zone.Enabled || zone.Weight <= 0.0f || zone.Values.empty() || scene.IsHidden(id)) continue;
			const float weight = zone.Weight * PostProcessZones::Reach(zone.Area, scene.GetWorldTransform(entity), zone.FadeDistance, eye);
			if (weight > 0.0f) zones.push_back({ &zone, weight });
		}
		std::stable_sort(zones.begin(), zones.end(), [](const Here& a, const Here& b) { return a.Zone->Priority < b.Zone->Priority; });
		for (const Here& z : zones) PostProcessZones::Mix(look, z.Zone->Values, z.Weight);
		return look;
	}

}
