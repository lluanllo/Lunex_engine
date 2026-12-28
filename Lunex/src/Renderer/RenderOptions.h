#pragma once

/**
 * @file RenderOptions.h
 * @brief Render options kept in the project settings (section "Rendering") that are not owned by
 * one renderer. Frustum culling lives in DeferredRenderer, post effects in PostProcessRenderer.
 */

namespace Lunex {

	struct RenderOptions {
		// OpenGL: mesh world transforms computed on the job workers (scenes with 64+ meshes)
		bool ParallelDrawCollection = true;
		// Vulkan: textures that are far away or hidden are kept smaller when the video memory runs out (TextureStreaming)
		bool TextureStreaming = true;
		float VideoMemoryLimit = 0.9f;   // of what the system lets the process have

		// Vulkan rasterizer: large meshes drawn by groups of triangles, each at the detail its size on screen needs
		// (Lod/MeshClusters.h), and foliage as voxels from afar (Lod/MeshVoxels.h). Without them, whole levels of detail
		bool VirtualGeometry = true;
		bool VoxelFoliage = true;

		static RenderOptions& Get() {
			static RenderOptions s_Options;
			return s_Options;
		}
	};

}
