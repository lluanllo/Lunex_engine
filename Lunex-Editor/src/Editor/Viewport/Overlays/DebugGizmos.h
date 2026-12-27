#pragma once

/**
 * @file DebugGizmos.h
 * @brief Wireframes the viewport draws over the scene with Renderer2D lines: the physics
 * colliders (2D and 3D) and the skeletons of animated meshes. The caller opens the
 * Renderer2D scene and sets the line width.
 */

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class Entity;

	namespace DebugGizmos {

		void DrawColliders2D(Scene& scene, const glm::vec4& color);
		void DrawColliders3D(Scene& scene, const glm::vec4& color);

		// Animator > Show Skeleton: bone segments, the selected / debugged bone highlighted
		void DrawSkeletons(Scene& scene);
		// The skeleton that the selected Bone Attachment goes with, its bone highlighted
		void DrawBoneAttachment(Scene& scene, Entity selected);

		// The navigation mesh (green; dearer areas orange), its volumes, modifiers, links and
		// obstacles, and the way of each agent while playing
		void DrawNavigation(Scene& scene);
		// The boxes of the gas domains and the shapes that feed them: bright when `active` is one of them or its domain
		void DrawGas(Scene& scene, Entity active);
		// The areas of the force fields, and the way the air goes in the active one
		void DrawForceFields(Scene& scene, Entity active);
		// The places with image settings of their own; of the active one, also where it starts to come in
		void DrawPostProcessZones(Scene& scene, Entity active);
		// The box that the active decal is projected in. (Its outline and pins are of DecalTool)
		void DrawDecal(Scene& scene, Entity active);
		void DrawLooseGround(Scene& scene, Entity active);
		// A red veil where the mask of a terrain protects it
		void DrawTerrainMask(Scene& scene, Entity terrain);
		// What each joint ties, from its anchor. (The handles of the active one are of JointTool)
		void DrawJoints(Scene& scene, Entity active);
		// Where the active object will break
		void DrawCracks(Scene& scene, Entity active);
		// The cells of a soft body, and the points that something holds
		void DrawSoftBody(Scene& scene, Entity active);
		// The edges of a lake or a river, and where its current goes
		void DrawWater(Scene& scene, Entity active);

	}

}
