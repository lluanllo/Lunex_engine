#pragma once

/**
 * @file PathTraceBridge.h
 * @brief What the scene renderer hands to VulkanPathTracer: one item per mesh, the frame's
 * buffers and environment; and the path tracer's statistics copied back into the view's.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

#include <vector>

namespace Lunex {
	class Mesh;
}

namespace Lunex::VulkanScene {

	struct FrameResources;
	class EnvironmentTexture;

	// `classicTextures`: maps of the classic material (null for graph materials or none)
	// Its shaders, parameters and images
	void SetTraceMaterial(PathTraceItem& item, const GraphBinding& gb, int material, const std::vector<VulkanTexture2D*>* classicTextures);
	PathTraceItem MakeTraceItem(const Mesh& mesh, const GPUMesh& g, const DrawItem& d, uint32_t subKey, uint32_t boneCount,
		const GraphBinding& gb, int material, const SceneFrameData& data, const std::vector<VulkanTexture2D*>* classicTextures, const RayVoxels::Made* voxels = nullptr);

	// The view's scene as the path tracer takes it (data.Traced filled: GatherTargets::Traced)
	PathTraceInput MakeTraceInput(const VulkanRenderView& view, const SceneFrameData& data, uint32_t lightCount, const FrameResources& frame,
		const FrameUBO& ubo, const EnvironmentTexture& environment);

	// Traces the view into the path tracer's images; false while it cannot (still compiling...)
	bool TraceView(VkCommandBuffer cmd, VulkanPathTracer& tracer, const VulkanRenderView& view, const SceneFrameData& data,
		uint32_t lightCount, const FrameResources& frame, const FrameUBO& ubo, const EnvironmentTexture& environment, const ReflectionTraceRequest& reflections = {});

	void CopyPathTracerStatistics(const VulkanPathTracer::Statistics& from, VulkanSceneRenderer::Statistics& to);

}
