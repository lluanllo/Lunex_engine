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

		// The navigation mesh (green; dearer areas orange), its volumes, modifiers, links and
		// obstacles, and the way of each agent while playing
		void DrawNavigation(Scene& scene);
		// The curve of a selected entity (its own, or the one its Route follows), its points and stops
		void DrawRoute(Scene& scene, const Entity& entity);

	}

}
