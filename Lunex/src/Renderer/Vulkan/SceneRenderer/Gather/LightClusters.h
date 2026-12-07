#pragma once

/**
 * @file LightClusters.h
 * @brief Which lights can reach each cluster of the view: the screen cut in kClusterCols x
 * kClusterRows tiles and the view depth in kClusterSlices slices (exponential: thin near the camera).
 * A light lands in every cluster its range (a sphere) can touch; directional lights in all of them.
 * Shading looks only at the lights of the cluster of its point (raster/lib/frame.glsl ClusterLights).
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <cstdint>
#include <vector>

namespace Lunex::VulkanScene {

	constexpr uint32_t kClusterCols = 16, kClusterRows = 9, kClusterSlices = 24;

	struct LightClusters {
		std::vector<uint32_t> Data;   // per cluster (first index into Data, count), then the light indices
		glm::vec4 Grid{ 0.0f };       // cols, rows, slices, 1 = in use (FrameUBO::Clusters)
		glm::vec4 Depth{ 0.0f };      // near, slices / log(far / near) (FrameUBO::ClusterDepth)
	};

	// Clusters of the view with this camera (the shaders find a point's cluster with projection * view)
	LightClusters BuildLightClusters(const std::vector<GPULight>& lights, const glm::mat4& view, const glm::mat4& projection);

}
