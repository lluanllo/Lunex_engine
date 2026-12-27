#pragma once

/**
 * @file DecalList.h
 * @brief The decals that a view shows, in the order they are painted: those of the scene (DecalComponent) and those that
 * the game left (DecalSystem::Spawn). Each renderer paints them its way.
 */

#include "Core/Core.h"
#include "DecalBox.h"
#include "Scene/Components/DecalComponent.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <vector>

namespace Lunex {

	class Scene;
	class MaterialInstance;
	struct ViewFrustum;

	struct DecalDraw {
		glm::mat4 World{ 1.0f };             // of the box, from -0.5 to 0.5; it looks down its Y axis
		glm::vec4 Tint{ 1.0f };              // a: opacity, with what the distance and the age take
		Ref<MaterialInstance> Material;      // null: the default one
		int Entity = -1;
		int Receiver = -1;                   // the only entity painted (-1: any)
		bool OnlyStill = false;              // not on what MovesAround
		bool Color = true, Normal = true, Surface = true;
		float FadeAngle = 0.5f, MaxAngle = 0.17f;   // cosines: whole up to the first, nothing from the second
		float SoftDepth = 0.25f;
		int Order = 0;
	};

	namespace DecalList {
		// Those in `frustum` (null: everywhere), seen from `eye`
		std::vector<DecalDraw> Gather(Scene& scene, const glm::vec3& eye, const ViewFrustum* frustum);
		// A character, a body that falls or is carried, or something that hangs from one
		bool MovesAround(Scene& scene, entt::entity entity);
	}

}
