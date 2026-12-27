#include "stpch.h"
#include "EntityIcons.h"

#include "Scene/Components.h"

namespace Lunex::EntityIcons {

	using UI::Icon;

	Icon IconOf(Entity entity) {
		if (entity.HasComponent<GroupComponent>()) return Icon::EntityGroup;
		if (entity.HasComponent<CameraComponent>()) return Icon::EntityCamera;
		if (entity.HasComponent<LightComponent>()) {
			switch (entity.GetComponent<LightComponent>().GetType()) {
				case LightType::Directional: return Icon::EntitySun;
				case LightType::Spot: return Icon::EntitySpotLight;
				default: return Icon::EntityPointLight;
			}
		}
		if (entity.HasComponent<LooseGroundComponent>()) return Icon::Raster;
		if (entity.HasComponent<AnimatorComponent>()) return Icon::EntitySkinnedMesh;
		if (entity.HasComponent<MeshComponent>()) return Icon::EntityMesh;
		if (entity.HasComponent<ParticleSystemComponent>() || entity.HasComponent<GasDomainComponent>() || entity.HasComponent<GasSourceComponent>()) return Icon::EntityParticles;
		if (entity.HasComponent<ForceFieldComponent>()) return Icon::Wind;
		if (entity.HasComponent<DecalComponent>()) return Icon::AssetMaterial;
		if (entity.HasComponent<PostProcessZoneComponent>()) return Icon::Palette;
		if (entity.HasComponent<SpriteRendererComponent>() || entity.HasComponent<CircleRendererComponent>()) return Icon::EntitySprite;
		if (entity.HasComponent<TextComponent>()) return Icon::AssetFont;
		if (entity.HasComponent<EnvironmentComponent>()) return Icon::EntityEnvironment;
		return Icon::EntityEmpty;
	}

	ImU32 ColorOf(Icon icon) {
		switch (icon) {
			case Icon::EntityGroup:       return IM_COL32(232, 178, 72, 255);
			case Icon::EntityCamera:      return IM_COL32(150, 190, 255, 255);
			case Icon::EntitySun:
			case Icon::EntityPointLight:
			case Icon::EntitySpotLight:   return IM_COL32(255, 214, 90, 255);
			case Icon::EntityMesh:        return IM_COL32(255, 150, 60, 255);
			case Icon::EntitySkinnedMesh: return IM_COL32(190, 130, 255, 255);
			case Icon::EntitySprite:      return IM_COL32(110, 210, 150, 255);
			case Icon::EntityParticles:   return IM_COL32(240, 120, 220, 255);
			case Icon::Wind:
			case Icon::Palette:
			case Icon::EntityEnvironment: return IM_COL32(120, 200, 230, 255);
			case Icon::AssetFont:         return IM_COL32(225, 225, 232, 255);
			case Icon::AssetPrefab:       return IM_COL32(64, 189, 235, 255);
			default:                      return IM_COL32(170, 170, 170, 255);
		}
	}

	const char* KindOf(Entity entity) {
		switch (IconOf(entity)) {
			case Icon::EntityGroup:       return "Group";
			case Icon::Palette:           return "Post Process Zone";
			case Icon::EntityCamera:      return "Camera";
			case Icon::EntitySun:         return "Directional Light";
			case Icon::EntitySpotLight:   return "Spot Light";
			case Icon::EntityPointLight:  return "Point Light";
			case Icon::EntitySkinnedMesh: return "Animated Mesh";
			case Icon::EntityMesh:        return "Mesh";
			case Icon::EntityParticles:   return "Particle System";
			case Icon::EntitySprite:      return "Sprite";
			case Icon::AssetFont:         return "Text";
			case Icon::Wind:              return "Force Field";
			case Icon::EntityEnvironment: return "Environment";
			default:                      return "Entity";
		}
	}

}
