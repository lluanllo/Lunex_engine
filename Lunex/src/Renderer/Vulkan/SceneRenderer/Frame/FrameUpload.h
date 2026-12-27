#pragma once

/**
 * @file FrameUpload.h
 * @brief The frame's data into this view slot's buffers and its descriptor sets 0 (frame) and
 * 2 (graph parameters). The lists are padded first so every binding has something valid.
 */

#include "Renderer/Vulkan/SceneRenderer/Passes/DrawBatches.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/ShadowLayout.h"
#include "Renderer/Lighting/LightClusters.h"

#include <vector>

namespace Lunex {
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	struct SceneResources;
	struct FrameResources;

	FrameUBO MakeFrameUBO(const VulkanRenderView& view, const glm::mat4& viewProj, const SceneResources& resources,
		const SceneFrameData& data, bool sunShadow, const SunShadowFit& sun, const glm::mat4& prevViewProj, bool reflections);   // `reflections`: traced ones will be drawn

	// The user's shaders (Passes/StylePass): their values into frame.Style, and what a texture of one reads (white: none)
	void UploadStyle(SceneResources& resources, FrameResources& frame, const StyleFrame& style);
	VkDescriptorImageInfo StyleTexture(const SceneResources& resources, const StyleStage& stage, int slot);

	// `sceneColor`: the refraction source (null: black)
	void UploadFrame(SceneResources& resources, FrameResources& frame, const FrameUBO& ubo, SceneFrameData& data,
		LocalShadowLayout& localShadows, LightClusters& clusters, std::vector<uint8_t>& vertices2D, DrawLists& lists, VulkanTexture2D* sceneColor);

}
