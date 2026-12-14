#pragma once

/**
 * @file RenderResolution.h
 * @brief The resolution a view's scene is drawn at and how it reaches the view's: as is, or
 * upscaled by DLSS (raster views of the editor with DLSS chosen and available).
 */

#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/Vulkan/Ngx/NgxRuntime.h"

#include <glm/glm.hpp>

namespace Lunex::VulkanScene {

	struct RenderResolution {
		uint32_t Width = 0, Height = 0;   // of the scene
		bool Dlss = false;
		RHI::Vk::Ngx::DlssQuality Quality = RHI::Vk::Ngx::DlssQuality::Quality;
		int Model = 0;                    // PostProcessConfig::DlssModel
		uint32_t JitterPhases = 8;        // frames of the sub-pixel pattern (more when upscaling)
	};

	RenderResolution ChooseRenderResolution(const VulkanRenderView& view, bool pathTrace);

	// The clip-space jitter of the meshes in the render's pixels, as the upscaler wants it
	inline glm::vec2 JitterInPixels(const glm::vec2& clipJitter, uint32_t width, uint32_t height) {
		return clipJitter * glm::vec2(static_cast<float>(width), static_cast<float>(height)) * 0.5f;
	}

}
