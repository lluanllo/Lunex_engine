#pragma once

/**
 * @file FroxelFog.h
 * @brief The World Volume of a raster view in a grid fitted to its frustum (raster/lib/fog_grid.glsl): the light
 * the fog scatters is computed once per cell instead of along the ray of every pixel, averaged over the frames
 * (each one samples another point of the cell) and added up from the viewer on. The volume pass reads the result
 * at the depth of each pixel.
 *
 * The local volumes are not in the grid: their smoke is finer than its cells.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/Image3D.h"
#include "RHI/Vulkan/VulkanTexture.h"

namespace Lunex::VulkanScene {

	// The grid of one view
	struct FogGrid {
		Ref<VulkanTexture2D> Reach;            // how far each column goes before its farthest surface
		std::unique_ptr<Image3D> History[2];   // [0] = newest
		std::unique_ptr<Image3D> Fog;          // this frame's samples of light, then light and transmittance up to the end of each slice
		glm::ivec4 Size{ 0 };                  // columns, rows, slices, pixels per column
		bool Valid = false;                    // History[0] is last frame's
		float Distance = 0.0f;                 // the fog's when it was made (the slices depend on it)
		uint32_t Frame = 0;
	};

	struct FogGridInput {
		VkDescriptorPool Pool = VK_NULL_HANDLE;
		VkDescriptorSet FrameSet = VK_NULL_HANDLE;
		VulkanTexture2D* Depth = nullptr;      // in its read-only layout
		glm::mat4 PrevViewProj{ 1.0f };        // what the frame set has as the last frame's camera
		bool KeepHistory = false;              // the view is the same one every frame
		float Distance = 0.0f;                 // how far the fog goes
	};

	class FroxelFog {
	public:
		// Slices of the grid at full quality
		static constexpr int kSlices = 64;
		// Its columns: 8 pixels wide, more in tall images (never over 135 rows: 4K costs and weighs what 1080p does)
		static constexpr uint32_t kColumnPixels = 8, kMaxRows = 135;

		// False when the grid cannot be made (no fog then). `slices`: more is finer along the view and costs in proportion.
		// Leaves grid.Fog and grid.Reach readable by the fragment shaders
		bool Update(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, FogGrid& grid, int slices, const FogGridInput& in);

	private:
		enum Step { Reach, Light, History, Integrate, kSteps };

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		bool EnsureImages(FogGrid& grid, uint32_t width, uint32_t height, int slices);
		VkDescriptorSet MakeSet(const FogGrid& grid, const FogGridInput& in) const;

		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Pipelines[kSteps] = {};
		bool m_Failed = false;
	};

}
