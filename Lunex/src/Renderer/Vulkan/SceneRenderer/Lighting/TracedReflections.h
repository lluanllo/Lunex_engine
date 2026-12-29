#pragma once

/**
 * @file TracedReflections.h
 * @brief Reflections of the raster main view whose rays are traced against the scene (GPUs with ray tracing): what is behind
 * the camera, out of the screen or hidden by something shows in mirrors and glossy floors, blurred as the surface is rough.
 *
 * Steps (raster/reflections): rays.comp picks a ray for each texel (half the view's size, or all of it), the path
 * tracer follows them (VulkanPathTracer::TraceRasterReflections, rt/reflection.rgen) and lights what they find, shade.comp adds
 * the ambient light of the probes and the sky, temporal.comp and filter.comp remove the noise and apply.comp puts it into the
 * lit image in place of the ambient reflection. The screen-space reflections, when they are on, take the texels they are
 * sure of: those send no ray.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "RHI/Vulkan/VulkanTexture.h"

namespace Lunex::VulkanScene {

	struct PassContext;

	struct ReflectionSettings {
		bool FullSize = false;          // a ray for each pixel (else one for every four)
		float MaxRoughness = 0.6f;      // rougher surfaces keep the light probes' reflection
		float Intensity = 1.0f;
	};
	// Of the view that is being drawn, with its quality level
	ReflectionSettings ReflectionSettingsOfView();

	class TracedReflections {
	public:
		// Before the scene is traced, for a view of width x height: where its rays and what they find go (empty: they cannot be drawn)
		ReflectionTraceRequest Reserve(uint32_t width, uint32_t height, bool fullSize);
		// Outside rendering, after the lighting and the screen-space reflections (`screen`: they are in ViewTargets::SSR). The
		// tracer built the scene of this frame with the request of Reserve
		void Draw(PassContext& pc, VulkanPathTracer& tracer, const ReflectionSettings& settings, bool screen);
		// Size of the images above
		uint32_t GetWidth() const { return m_Width; }
		uint32_t GetHeight() const { return m_Height; }

		// The same rays for a smooth surface that is drawn over the lit image (water), after Draw: from images of the size of
		// these reflections with its normals (w: roughness; 0: nothing there) and its depth. Color * share, share and, in z, the
		// distance of the surface: readable by fragment shaders until the next frame. Empty: nothing was traced
		struct Mirror { const VulkanTexture2D* Color = nullptr; const VulkanTexture2D* Info = nullptr; };
		Mirror Follow(PassContext& pc, VulkanPathTracer& tracer, const ReflectionSettings& settings, VulkanTexture2D& normals, VulkanTexture2D& depth);

		// The next frame starts without a past
		void Forget() { m_Valid = false; }

	private:
		enum Step { Rays, MirrorRays, Shade, Temporal, Filter, Apply, kSteps };
		struct Push { glm::ivec4 Size; glm::vec4 Look; glm::ivec4 Info; };

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		void EnsureImages();
		VkDescriptorSet MakeSet(const PassContext& pc, const VulkanTexture2D& color, const VulkanTexture2D& info, const VulkanTexture2D& outColor, const VulkanTexture2D& outInfo,
			const VulkanTexture2D* normals = nullptr, const VulkanTexture2D* depth = nullptr) const;   // (instead of those of the view)
		void Run(const PassContext& pc, Step step, VkDescriptorSet set, const Push& push, uint32_t width, uint32_t height) const;

		uint32_t m_Width = 0, m_Height = 0;
		int m_Newest = 0;                            // of the histories
		bool m_Valid = false, m_Failed = false;
		Buffer m_Rays, m_Hits;
		Ref<VulkanTexture2D> m_Color[2], m_Info;     // of this frame
		Ref<VulkanTexture2D> m_OldColor[2], m_OldInfo[2];
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Pipelines[kSteps] = {};
	};

}
