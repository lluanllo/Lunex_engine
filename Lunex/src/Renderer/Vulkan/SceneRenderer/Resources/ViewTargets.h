#pragma once

/**
 * @file ViewTargets.h
 * @brief Images and per-frame buffers of one view (editor viewport, camera preview, each
 * offscreen preview slot). Images are created at the view's size and resized with it; the
 * optional ones (refraction copy, bloom chain, screen-space GI, world volume, flare, blur) on first use.
 *
 * Two resolutions when the view upscales (Frame/RenderResolution.h): the scene (G-buffer, lighting, transparent
 * pass) is drawn at RenderWidth x RenderHeight, then the upscale pass puts output-resolution
 * images into HDR, Depth, Entity and Velocity (SwapToOutput) and everything after it works at
 * the view's size. Width/Height are always the size of the images in those four now.
 */

#include "Renderer/Vulkan/SceneRenderer/Geometry/ClusterCulling.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/EyeMeter.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/MotionHistory.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/RenderResolution.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/CloudLayer.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/FroxelFog.h"
#include "RHI/Vulkan/Ngx/DlssFeature.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <vector>

namespace Lunex::VulkanScene {

	// Per view and frame in flight
	struct FrameResources {
		DynamicBuffer Frame, Lights, Bones, Materials, GraphParams, Vertices2D, LocalShadows, LightClusters, Volumes;
		DynamicBuffer ForceFields;   // (of the particles)
		DynamicBuffer PaintWeights;  // weight paint of a mesh without skeleton: a float per vertex
		DynamicBuffer Emitters, ShadowEmitters, MeshEmitters;   // of GPU particles; as the last frame left them, those that cast a shadow and those of models
		DynamicBuffer Gas;                          // GPUGasDomain, one every kGasDomainStride
		DynamicBuffer Liquid;                          // the same, of the liquids
		DynamicBuffer Style;                        // values of the user's shaders: the lighting, then each effect
		DynamicBuffer Water;                        // of each: WaterLook, then its WaterVertex
		DynamicBuffer ClusterJobs, ClusterViews, ClusterChunks, ClusterLooks;   // of Geometry/ClusterCulling
		Buffer ClusterReadback;                     // how many it drew (on demand)
		bool ClusterPending = false;
		DynamicBuffer Decals, DecalMovers;          // GPUDecal; a bit for each entity that moves around
		DynamicBuffer Instances, DrawList;          // GPUInstance per object; indices into it, in draw order
		VkDescriptorPool Pool = VK_NULL_HANDLE;    // reset at the start of each use of the slot
		VkDescriptorSet Set0 = VK_NULL_HANDLE, GraphSet = VK_NULL_HANDLE;
		Buffer Readback;                           // entity under the mouse
		bool ReadbackPending = false;
		Buffer RegionReadback;                     // entity IDs of a box selection (grows on demand)
		glm::ivec4 RegionPending{ 0 };             // rectangle copied into it (width 0 = none)
		Buffer EyeReadback;                        // histogram of the image (eye adaptation, on demand)
		bool EyePending = false;
		bool TimestampsPending = false;
	};

	struct ViewTargets {
		Ref<VulkanTexture2D> HDR, Entity, Depth, Output, Mask, SceneColor;
		// G-buffer (shaders: lib/gbuffer.glsl) and what the lighting pass adds for the screen-space passes
		Ref<VulkanTexture2D> Emission, NormalRough, Surface, Albedo, Lobes, Velocity;
		Ref<VulkanTexture2D> Specular, SSR;                // reflection weight (lighting pass), reflections (half size: the resolve filters them)
		Ref<VulkanTexture2D> Reflection;                   // ambient reflection the lighting pass added (SSR replaces it)
		Ref<VulkanTexture2D> Occlusion[2];                 // ambient occlusion ([0] what the lighting pass reads) and its blur
		Ref<VulkanTexture2D> GITrace, GIHistory[2], GIFilter;   // screen-space GI (half resolution, on demand)
		bool GIValid = false;
		glm::mat4 GIPrevViewProj{ 1.0f };
		Ref<VulkanTexture2D> Volume[2];                    // local volumes: march and blur (half resolution, on demand)
		FogGrid Fog;                                       // world volume (on demand)
		CloudView Clouds;                                  // clouds (on demand)
		Ref<VulkanTexture2D> SceneDepth;                   // of the opaque scene, while water is drawn over it (on demand)
		Ref<VulkanTexture2D> LiquidDistance[2], LiquidNearest, LiquidThickness;   // the drops of a liquid (on demand)
		Ref<VulkanTexture2D> DecalNormals;                 // NormalRough before the decals (on demand)
		Ref<VulkanTexture2D> Flare, Blur;                  // lens flare, depth of field (and motion blur)
		Ref<VulkanTexture2D> GodRays;                      // light shafts (half resolution, on demand)
		MotionHistory Motion;                              // last frame's camera and transforms
		Ref<VulkanTexture2D> TemporalHistory, TemporalNext; // temporal anti-aliasing (on demand)
		bool TemporalValid = false;
		Ref<VulkanTexture2D> ToneMapped, Styled;           // 8-bit image FXAA and the user's effects read, and its twin (on demand)
		std::vector<Ref<VulkanTexture2D>> Bloom;
		DepthPyramid Pyramid;                              // to leave out the clusters behind something (on demand)
		ViewEye Eye;                                       // eye adaptation
		float EyeExposure = 1.0f;                          // what it multiplies the exposure by this frame

		// Upscaling: the output-resolution twins of HDR (the upscaler writes it), Depth, Entity, Velocity
		// (rebuilt from the scene's), the full motion vectors DLSS reads (render resolution), and what the engine's own
		// upscaler keeps of the last frames (read, written)
		struct UpscaleImages { Ref<VulkanTexture2D> HDR, Depth, Entity, Velocity, Motion, History, Next; } Upscale;
		RHI::Vk::Ngx::DlssFeature Dlss;
		bool UpscaleValid = false;                         // the upscaler's history can be used
		Upscaler UpscaledBy = Upscaler::None;              // whose history it is
		bool PathTraced = false;                           // the last Render traced the view (no mesh motion in Velocity)

		uint32_t Width = 0, Height = 0;                    // of HDR / Depth / Entity / Velocity now
		uint32_t OutputWidth = 0, OutputHeight = 0;        // the view's
		uint32_t RenderWidth = 0, RenderHeight = 0;        // the scene's
		FrameResources Frames[kFramesInFlight];

		// Creates or resizes the images for a view of outputW x outputH whose scene is drawn at
		// renderW x renderH (the optional ones are dropped and made again on demand). Puts the
		// render-resolution images back first
		void Resize(uint32_t outputW, uint32_t outputH, uint32_t renderW, uint32_t renderH);
		bool Upscales() const { return RenderWidth != OutputWidth || RenderHeight != OutputHeight; }
		uint32_t SSRWidth() const { return std::max(1u, (RenderWidth + 1) / 2); }
		uint32_t SSRHeight() const { return std::max(1u, (RenderHeight + 1) / 2); }
		// The upscaled image (and, when the sizes differ, the rebuilt depth / entities / velocity)
		// take the place of the scene's until the next Resize
		void SwapToOutput();
		// The images of an upscaler for the current sizes
		void EnsureUpscaleImages(Upscaler method);
		// Scratch HDR image at the current size (blur, temporal resolve): storage too, so it can
		// rotate with the upscaler's output
		const Ref<VulkanTexture2D>& EnsureBlur();
		// Mipmapped copy of the opaque HDR image (refraction and screen-space source)
		const Ref<VulkanTexture2D>& GetSceneColor();
		void EnsureBloom(int levels);
		void EnsureGI();
		void EnsureVolume();
		void EnsureOcclusion();
		void EnsureLiquid();
		void EnsureDecalNormals();
		// Copies HDR into the scene color and builds its mips
		void CopyHDRToSceneColor(VkCommandBuffer cmd);
		// Copies Depth into SceneDepth, readable by the shaders
		void CopyDepthToSceneDepth(VkCommandBuffer cmd);

	private:
		void SwapToRender();
		bool m_SwappedHDR = false, m_SwappedAttributes = false;
	};

}
