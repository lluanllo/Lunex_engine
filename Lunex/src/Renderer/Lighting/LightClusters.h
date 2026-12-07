#pragma once

/**
 * @file LightClusters.h
 * @brief Which lights can reach each cluster of the view (OpenGL and Vulkan): the screen cut in
 * kClusterCols x kClusterRows tiles and the view depth in kClusterSlices slices (exponential: thin
 * near the camera). A light lands in every cluster its reach (a sphere) can touch; lights that
 * reach everywhere (directional) in all of them. Shading looks only at the lights of the cluster
 * of its point (vulkan raster/lib/frame.glsl, opengl lib/lights.glsl: ClusterLights).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	constexpr uint32_t kClusterCols = 16, kClusterRows = 9, kClusterSlices = 24;

	// How far a light shines, in world space
	struct LightReach {
		enum class Kind : uint8_t { Nothing, Sphere, Everywhere };
		Kind Type = Kind::Nothing;
		glm::vec3 Center{ 0.0f };
		float Radius = 0.0f;

		static LightReach Sphere(const glm::vec3& center, float radius) { return { Kind::Sphere, center, radius }; }
		static LightReach All() { return { Kind::Everywhere, glm::vec3(0.0f), 0.0f }; }
		static LightReach None() { return {}; }
	};

	struct LightClusters {
		std::vector<uint32_t> Data;   // per cluster (first index into Data, count), then the light indices
		glm::vec4 Grid{ 0.0f };       // cols, rows, slices, 1 = in use
		glm::vec4 Depth{ 0.0f };      // near, slices / log(far / near)
	};

	// Clusters of the view with this camera (the shaders find a point's cluster with projection * view).
	// lights[i] is the reach of light i: the indices in Data are those of the shaders' light list
	LightClusters BuildLightClusters(const std::vector<LightReach>& lights, const glm::mat4& view, const glm::mat4& projection);

}
