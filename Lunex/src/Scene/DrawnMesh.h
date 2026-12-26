#pragma once

/**
 * @file DrawnMesh.h
 * @brief What is drawn of an entity with a mesh, for every renderer: its model, or its pieces once it broke, where it
 * is and the matrices its vertices follow.
 */

#include "Scene/Components/AnimationComponents.h"
#include "Scene/Components/MeshComponents.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace Lunex {

	struct DrawnMesh {
		const Model* Shown = nullptr;                      // null: nothing
		glm::mat4 World{ 1.0f };
		const std::vector<glm::mat4>* Palette = nullptr;   // null: it does not follow bones
		uint32_t Bones = 0;                                // (packed palettes have the matrices of twice as many)
		const MeshPieces* Pieces = nullptr;
	};

	inline const std::vector<glm::mat4>* DrawnPalette(const MeshComponent& mesh, const AnimatorComponent* animator) {
		if (mesh.Pieces) return &mesh.Pieces->Palette;
		return animator && !animator->BoneMatrices.empty() ? &animator->SkinPalette() : nullptr;
	}

	inline DrawnMesh DrawnMeshOf(Scene& scene, Entity entity) {
		DrawnMesh drawn;
		const MeshComponent& mesh = entity.GetComponent<MeshComponent>();
		drawn.Shown = mesh.DrawnModel().get();
		if (!drawn.Shown) return drawn;
		drawn.Pieces = mesh.Pieces.get();
		drawn.World = drawn.Pieces ? drawn.Pieces->Transform : scene.GetWorldTransform(entity);
		const AnimatorComponent* animator = entity.HasComponent<AnimatorComponent>() ? &entity.GetComponent<AnimatorComponent>() : nullptr;
		drawn.Palette = DrawnPalette(mesh, animator);
		if (drawn.Palette) drawn.Bones = static_cast<uint32_t>(drawn.Pieces ? drawn.Palette->size() : animator->BoneMatrices.size());
		return drawn;
	}

}
