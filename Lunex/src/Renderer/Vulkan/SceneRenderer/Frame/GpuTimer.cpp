#include "stpch.h"
#include "GpuTimer.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"

namespace Lunex::VulkanScene {

	GpuTimer::GpuTimer(SceneResources& resources, FrameResources& frame, uint32_t viewID)
		: m_Resources(resources), m_Frame(frame), m_FirstQuery(kTimerStamps * (viewID * kFramesInFlight + VulkanContext::Get().GetFrameIndex())) {}

	float GpuTimer::ReadPrevious(std::array<float, kRasterPassCount>& passes) {
		passes.fill(0.0f);
		float ms = -1.0f;
		if (m_Frame.TimestampsPending && m_Resources.Timestamps) {
			auto& ctx = VulkanContext::Get();
			uint64_t ticks[kTimerStamps] = {};
			if (vkGetQueryPoolResults(ctx.GetDevice(), m_Resources.Timestamps, m_FirstQuery, kTimerStamps, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
				const float toMs = ctx.GetProperties().limits.timestampPeriod * 1e-6f;
				for (uint32_t i = 0; i < kRasterPassCount; i++) passes[i] = static_cast<float>(ticks[i + 1] - ticks[i]) * toMs;
				ms = static_cast<float>(ticks[kTimerStamps - 1] - ticks[0]) * toMs;
			}
			m_Frame.TimestampsPending = false;
		}
		return ms;
	}

	void GpuTimer::Begin(VkCommandBuffer cmd) {
		if (!m_Resources.Timestamps) return;
		vkCmdResetQueryPool(cmd, m_Resources.Timestamps, m_FirstQuery, kTimerStamps);
		vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_NONE, m_Resources.Timestamps, m_FirstQuery);
	}

	void GpuTimer::Mark(VkCommandBuffer cmd, RasterPass pass) {
		if (!m_Resources.Timestamps) return;
		vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_Resources.Timestamps, m_FirstQuery + 1 + static_cast<uint32_t>(pass));
	}

	void GpuTimer::End() {
		if (m_Resources.Timestamps) m_Frame.TimestampsPending = true;
	}

}
