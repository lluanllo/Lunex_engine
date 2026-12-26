#pragma once

/**
 * @file SurfacePick.h
 * @brief The point of the scene under a pixel of the viewport, on the triangles of its meshes: what
 * the editor places goes on the floor it sees, not on an imaginary plane.
 */

#include "Scene/Entity.h"
#include "ViewportProjection.h"

#include <optional>
#include <unordered_set>
#include <vector>

namespace Lunex::SurfacePick {

	struct Hit { glm::vec3 Point{ 0.0f }, Normal{ 0.0f, 1.0f, 0.0f }; Entity Of; };

	// Hidden and animated meshes are not looked at, nor the ones in `skip`
	std::optional<Hit> Pick(Scene& scene, const ViewportProjection::Ray& ray, const std::unordered_set<uint32_t>& skip = {});
	// The triangles around a point, for many rays there: the scene is looked through once
	class Patch {
	public:
		Patch(Scene& scene, const glm::vec3& center, float radius, const std::unordered_set<uint32_t>& skip = {});
		// The nearest one no farther than `limit` (the ray's direction has length 1)
		std::optional<Hit> Cast(const ViewportProjection::Ray& ray, float limit) const;

	private:
		struct Face { glm::vec3 A, B, C; Entity Of; };
		std::vector<Face> m_Faces;
	};

	// The same, else the horizontal plane at `height`, else a point in front of the camera
	glm::vec3 PickOrGround(Scene& scene, const ViewportProjection& projection, const glm::vec2& pixel, float height, const std::unordered_set<uint32_t>& skip = {});

}
