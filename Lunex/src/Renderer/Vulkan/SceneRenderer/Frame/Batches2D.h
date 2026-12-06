#pragma once

/**
 * @file Batches2D.h
 * @brief Renderer2D batches captured under Vulkan (sprites, circles, lines, text, editor icons and
 * gizmos): packed into one vertex buffer per frame and drawn in their layer, the HDR scene
 * (before bloom) or the 8-bit overlay (after tone mapping).
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

#include <vector>

namespace Lunex::VulkanScene {

	struct SceneResources;
	struct FrameResources;

	struct Packed2D {
		const std::vector<Vulkan2DBatch>* Batches = nullptr;
		std::vector<VkDeviceSize> Offsets;   // of each batch in Vertices
		std::vector<uint8_t> Vertices;
		bool HasScene = false, HasOverlay = false;
	};

	Packed2D Pack2D(const std::vector<Vulkan2DBatch>& batches);

	// Records the batches of one layer (the frame's vertex buffer holds Packed2D::Vertices)
	void Draw2D(VkCommandBuffer cmd, SceneResources& resources, FrameResources& frame, const Packed2D& packed, bool overlay,
		VulkanSceneRenderer::Statistics& stats);

}
