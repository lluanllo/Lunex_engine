#include "stpch.h"
#include "TracedLight.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"

namespace Lunex::VulkanScene {

	void TracedLight::Place(const glm::vec3& camera, const glm::vec3& forward, const TracedLightSettings& settings, VulkanPathTracer& tracer, FrameUBO& ubo) {
		m_UseProbes = settings.UseProbes;
		if (m_UseProbes) m_Probes.Place(camera, forward, settings.Probes, ubo);
		m_Caustics = settings.Caustics ? tracer.ReserveRasterCaustics() : CausticMap{};
		ubo.Caustics = glm::vec4(m_Caustics.IsValid() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
	}

	bool TracedLight::Update(VkCommandBuffer cmd, VulkanPathTracer& tracer, const PathTraceInput& in, const ReflectionTraceRequest& reflections) {
		const ProbeTraceRequest probes = m_UseProbes ? m_Probes.BeginTrace(cmd) : ProbeTraceRequest{};
		const bool traced = tracer.TraceRasterLight(cmd, in, { probes, m_Caustics.IsValid(), reflections });
		if (m_UseProbes) m_Probes.EndTrace(cmd, traced);
		if (!traced && m_Caustics.IsValid()) {
			// No photons this frame: radius 0 (the map may hold another frame's, or nothing yet)
			GpuBarrier(cmd, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_NONE);
			vkCmdFillBuffer(cmd, m_Caustics.Params, 0, VK_WHOLE_SIZE, 0);
			GpuBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
		}
		return traced;
	}

}
