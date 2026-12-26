#include "stpch.h"
#include "FrameCounters.h"

#include "Core/FrameProfiler.h"
#include "RHI/RHI.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

namespace Lunex {

	void ReportFrameCounters() {
		FrameProfiler::RenderCounters counters;
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			const auto& vk = VulkanSceneRenderer::Get().GetStats();
			counters.GeometryDrawCalls = vk.DrawCalls + vk.ShadowDrawCalls;
			counters.GeometryInstances = vk.Instances + vk.ShadowInstances;
			counters.Meshes = vk.Meshes;
			counters.CulledMeshes = vk.Culled;
			counters.Triangles = vk.Triangles;
			counters.FullTriangles = vk.FullTriangles;
			counters.Clusters = vk.Clusters;
			counters.HiddenClusters = vk.HiddenClusters;
			for (uint32_t i = 0; i < VulkanSceneRenderer::Statistics::kPassGroups; i++)
				FrameProfiler::ReportGpuPass(i, VulkanSceneRenderer::PassName(i), vk.PassMs[i]);
			FrameProfiler::ReportGpuTime("Vulkan scene", vk.GpuMs);
		}
		else {
			const auto deferred = DeferredRenderer::GetStats();
			const auto stats3D = Renderer3D::GetStats();
			counters.GeometryDrawCalls = deferred.GeometryDrawCalls + stats3D.DrawCalls;
			counters.LightingDrawCalls = deferred.LightingDrawCalls;
			counters.Meshes = deferred.MeshCount + stats3D.MeshCount;
			counters.CulledMeshes = deferred.CulledMeshes;
			counters.Triangles = static_cast<uint64_t>(deferred.TriangleCount) + stats3D.TriangleCount;
		}
		const auto stats2D = Renderer2D::GetStats();
		counters.DrawCalls2D = stats2D.DrawCalls;
		counters.Quads2D = stats2D.QuadCount;
		FrameProfiler::SetRenderCounters(counters);
	}

}
