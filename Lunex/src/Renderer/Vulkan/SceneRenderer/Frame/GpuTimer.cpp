#include "stpch.h"
#include "GpuTimer.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"

namespace Lunex::VulkanScene {

	GpuTimer::GpuTimer(SceneResources& resources, FrameResources& frame, uint32_t viewID)
		: m_Resources(resources), m_Frame(frame), m_FirstQuery(2 * (viewID * kFramesInFlight + VulkanContext::Get().GetFrameIndex())) {}

	float GpuTimer::ReadPrevious() {
		float ms = -1.0f;
		if (m_Frame.TimestampsPending && m_Resources.Timestamps) {
			auto& ctx = VulkanContext::Get();
			uint64_t ticks[2] = {};
			if (vkGetQueryPoolResults(ctx.GetDevice(), m_Resources.Timestamps, m_FirstQuery, 2, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
				ms = static_cast<float>(ticks[1] - ticks[0]) * ctx.GetProperties().limits.timestampPeriod * 1e-6f;
			m_Frame.TimestampsPending = false;
		}
		return ms;
	}

	void GpuTimer::Begin(VkCommandBuffer cmd) {
		if (!m_Resources.Timestamps) return;
		vkCmdResetQueryPool(cmd, m_Resources.Timestamps, m_FirstQuery, 2);
		vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_NONE, m_Resources.Timestamps, m_FirstQuery);
	}

	void GpuTimer::End(VkCommandBuffer cmd) {
		if (!m_Resources.Timestamps) return;
		vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_Resources.Timestamps, m_FirstQuery + 1);
		m_Frame.TimestampsPending = true;
	}

}
