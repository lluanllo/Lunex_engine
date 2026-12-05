#include "stpch.h"
#include "TraceFrame.h"

namespace Lunex::PathTrace {

	void FrameContext::BindCompute(VkPipeline pipeline) const {
		vkCmdBindPipeline(Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
		vkCmdBindDescriptorSets(Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, State.Pipelines.Layout, 0, 2, Sets, 0, nullptr);
	}

	const LightRecord* FrameContext::LightRecords() const {
		return In.LightsData && In.LightsSize >= In.PunctualCount * sizeof(LightRecord) ? static_cast<const LightRecord*>(In.LightsData) : nullptr;
	}

}
