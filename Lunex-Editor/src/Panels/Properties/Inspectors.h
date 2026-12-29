#pragma once

/**
 * @file Inspectors.h
 * @brief The inspectors of the components: each one draws the card of its component in the
 * Properties panel (Inspectors/<Name>Inspector.cpp). ComponentInspectorRegistry lists them.
 */

#include "Core/Core.h"
#include "Scene/Entity.h"

#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class MaterialAsset;
	class Scene;
	namespace Anim { struct DrivenProperty; }

	// What an inspector may need from the panel that shows it
	struct InspectorContext {
		Scene* ActiveScene = nullptr;
		std::function<void(Ref<MaterialAsset>)> OnMaterialEdit;   // "Nodes" button of a material
	};

	namespace Inspectors {
		// Object
		void DrawTransform(Entity entity, InspectorContext& context);
		// Rendering
		void DrawCamera(Entity entity, InspectorContext& context);
		void DrawMesh(Entity entity, InspectorContext& context);
		void DrawMaterial(Entity entity, InspectorContext& context);
		void DrawLight(Entity entity, InspectorContext& context);
		void DrawParticleSystem(Entity entity, InspectorContext& context);
		void DrawSpriteRenderer(Entity entity, InspectorContext& context);
		void DrawCircleRenderer(Entity entity, InspectorContext& context);
		void DrawTextRenderer(Entity entity, InspectorContext& context);
		void DrawNature(Entity entity, InspectorContext& context);
		void DrawHair(Entity entity, InspectorContext& context);
		void DrawGeometryNodes(Entity entity, InspectorContext& context);
		void DrawTerrain(Entity entity, InspectorContext& context);
		void DrawVolume(Entity entity, InspectorContext& context);
		void DrawGasDomain(Entity entity, InspectorContext& context);
		void DrawGasSource(Entity entity, InspectorContext& context);
		void DrawForceField(Entity entity, InspectorContext& context);
		void DrawPostProcessZone(Entity entity, InspectorContext& context);
		void DrawDecal(Entity entity, InspectorContext& context);
		void DrawLooseGround(Entity entity, InspectorContext& context);
		void DrawCurve(Entity entity, InspectorContext& context);
		void DrawRoute(Entity entity, InspectorContext& context);
		// Animation
		void DrawAnimator(Entity entity, InspectorContext& context);
		void DrawRig(Entity entity, InspectorContext& context);
		void DrawSkinWeights(Entity entity, InspectorContext& context);
		void DrawShapeKeys(Entity entity, InspectorContext& context);
		void DrawArmature(Entity entity, InspectorContext& context);
		// A driver's settings and variables (Rig drivers, shape key drivers); `value` shown when given
		bool DrawDriverFields(Anim::DrivenProperty& driver, Scene* scene, const std::vector<std::string>& bones, const float* value, bool valid);
		// Logic
		void DrawScript(Entity entity, InspectorContext& context);
		void DrawBlueprint(Entity entity, InspectorContext& context);
		// Gameplay
		void DrawBehaviorTree(Entity entity, InspectorContext& context);
		void DrawSequence(Entity entity, InspectorContext& context);
		void DrawNavMeshVolume(Entity entity, InspectorContext& context);
		void DrawNavModifier(Entity entity, InspectorContext& context);
		void DrawNavLink(Entity entity, InspectorContext& context);
		void DrawNavObstacle(Entity entity, InspectorContext& context);
		void DrawNavAgent(Entity entity, InspectorContext& context);
		void DrawPerception(Entity entity, InspectorContext& context);
		void DrawGameplayTags(Entity entity, InspectorContext& context);
		void DrawInteractable(Entity entity, InspectorContext& context);
		void DrawInteractor(Entity entity, InspectorContext& context);
		// Audio
		void DrawAudioSource(Entity entity, InspectorContext& context);
		void DrawAudioListener(Entity entity, InspectorContext& context);
		void DrawAudioReverbZone(Entity entity, InspectorContext& context);
		void DrawAudioParameter(Entity entity, InspectorContext& context);
		void DrawFootsteps(Entity entity, InspectorContext& context);
		void DrawMusic(Entity entity, InspectorContext& context);
		void DrawNetworkObject(Entity entity, InspectorContext& context);
		// Interface
		void DrawUIElement(Entity entity, InspectorContext& context);
		void DrawUICanvas(Entity entity, InspectorContext& context);
		// Physics
		void DrawRigidbody3D(Entity entity, InspectorContext& context);
		void DrawBoxCollider3D(Entity entity, InspectorContext& context);
		void DrawSphereCollider3D(Entity entity, InspectorContext& context);
		void DrawCapsuleCollider3D(Entity entity, InspectorContext& context);
		void DrawCylinderCollider3D(Entity entity, InspectorContext& context);
		void DrawConeCollider3D(Entity entity, InspectorContext& context);
		void DrawMeshCollider3D(Entity entity, InspectorContext& context);
		void DrawCharacterController3D(Entity entity, InspectorContext& context);
		void DrawCable(Entity entity, InspectorContext& context);
		void DrawJoint(Entity entity, InspectorContext& context);
		void DrawBoneAttachment(Entity entity, InspectorContext& context);
		void DrawCloth(Entity entity, InspectorContext& context);
		void DrawDestructible(Entity entity, InspectorContext& context);
		void DrawSoftBody(Entity entity, InspectorContext& context);
		void DrawWater(Entity entity, InspectorContext& context);
		void DrawRenderStyle(Entity entity, InspectorContext& context);
		// The collision layers of the project that have a name
		void PropertyLayer(int& layer);
		void DrawRagdoll(Entity entity, InspectorContext& context);
		void DrawRigidbody2D(Entity entity, InspectorContext& context);
		void DrawBoxCollider2D(Entity entity, InspectorContext& context);
		void DrawCircleCollider2D(Entity entity, InspectorContext& context);
	}

}
