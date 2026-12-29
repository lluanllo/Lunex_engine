#include "stpch.h"
#include "ShaderBindingTable.h"
#include "MaterialPipelineCompiler.h"

#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"
#include "Log/Log.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace Lunex::PathTrace {

	bool PipelineVariant::MakeTable(VkPipeline pipeline, const std::vector<uint64_t>& keys) {
		const uint32_t materials = static_cast<uint32_t>(keys.size());
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		const auto& props = ctx.GetRayTracingProperties();
		const uint32_t handleSize = props.shaderGroupHandleSize;
		const uint32_t stride = (handleSize + props.shaderGroupHandleAlignment - 1) & ~(props.shaderGroupHandleAlignment - 1);
		auto alignBase = [&](VkDeviceSize v) { return (v + props.shaderGroupBaseAlignment - 1) & ~static_cast<VkDeviceSize>(props.shaderGroupBaseAlignment - 1); };
		const uint32_t groupCount = kBaseGroups + materials * 3;
		std::vector<uint8_t> handles(static_cast<size_t>(groupCount) * handleSize);
		if (Ext.GroupHandles(dev, pipeline, 0, groupCount, handles.size(), handles.data()) != VK_SUCCESS) return false;

		const VkDeviceSize oneRaygen = alignBase(stride), raygenSize = (kBaseGroups - 2) * oneRaygen, missSize = alignBase(2 * stride), hitSize = alignBase(static_cast<VkDeviceSize>(2) * materials * stride), callSize = alignBase(static_cast<VkDeviceSize>(materials) * stride);
		std::vector<uint8_t> table(raygenSize + missSize + hitSize + callSize, 0);
		auto put = [&](VkDeviceSize offset, uint32_t group) { std::memcpy(table.data() + offset, handles.data() + static_cast<size_t>(group) * handleSize, handleSize); };
		// Ray generation: the path one, then groups 3... of the base library; then the two misses
		put(0, 0);
		for (uint32_t i = 1; i < kBaseGroups - 2; i++) put(i * oneRaygen, i + 2);
		put(raygenSize, 1);
		put(raygenSize + stride, 2);
		for (uint32_t i = 0; i < materials; i++) {
			put(raygenSize + missSize + static_cast<VkDeviceSize>(2 * i) * stride, kBaseGroups + 3 * i);
			put(raygenSize + missSize + static_cast<VkDeviceSize>(2 * i + 1) * stride, kBaseGroups + 3 * i + 1);
			put(raygenSize + missSize + hitSize + static_cast<VkDeviceSize>(i) * stride, kBaseGroups + 3 * i + 2);
		}
		Drop(SBT);
		// In video memory: every hit reads its record
		SBT = Upload(table.data(), table.size(), VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR);
		const VkDeviceAddress start = SBT.Address;   // buffers are aligned to 256
		VkStridedDeviceAddressRegionKHR* raygens[] = { &Raygen, &RaygenCache, &RaygenCaustics, &RaygenDirect, &RaygenReuse, &RaygenFirst, &RaygenNext, &RaygenOpacity,
			&RaygenVisible, &RaygenRest, &RaygenChain, &RaygenJobs, &RaygenOne, &RaygenHit, &RaygenWaveJobs, &RaygenProbe, &RaygenAir, &RaygenReflection };
		static_assert(sizeof(raygens) / sizeof(raygens[0]) == kBaseGroups - 2);
		for (uint32_t i = 0; i < kBaseGroups - 2; i++) *raygens[i] = { start + i * oneRaygen, oneRaygen, oneRaygen };
		Miss = { start + raygenSize, stride, missSize };
		Hit = { start + raygenSize + missSize, stride, hitSize };
		Callable = { start + raygenSize + missSize + hitSize, stride, callSize };
		if (Ext.StackSize && std::getenv("LUNEX_BENCHMARK")) {
			// State saved around every trace call: what really costs (see PHOTON notes)
			VkDeviceSize chit = 0, call = 0;
			for (uint32_t i = 0; i < materials; i++) {
				if (!MaterialPipelineCompiler::IsDecal(keys[i])) chit = std::max(chit, Ext.StackSize(dev, pipeline, kBaseGroups + 3 * i, VK_SHADER_GROUP_SHADER_CLOSEST_HIT_KHR));
				call = std::max(call, Ext.StackSize(dev, pipeline, kBaseGroups + 3 * i + 2, VK_SHADER_GROUP_SHADER_GENERAL_KHR));
			}
			LNX_LOG_INFO("Path tracer stack: ray generation {0}, cache {1}, closest hit {2}, callable {3} bytes ({4} materials)", Ext.StackSize(dev, pipeline, 0, VK_SHADER_GROUP_SHADER_GENERAL_KHR),
				Ext.StackSize(dev, pipeline, 3, VK_SHADER_GROUP_SHADER_GENERAL_KHR), chit, call, materials);
		}
		return true;
	}

	void PipelineVariant::Trace(VkCommandBuffer cmd, const VkStridedDeviceAddressRegionKHR& raygen, uint32_t width, uint32_t height, uint32_t depth) const {
		Ext.CmdTrace(cmd, &raygen, &Miss, &Hit, &Callable, width, height, depth);
	}

	void PipelineVariant::TraceIndirect(VkCommandBuffer cmd, const VkStridedDeviceAddressRegionKHR& raygen, VkDeviceAddress arguments) const {
		Ext.CmdTraceIndirect(cmd, &raygen, &Miss, &Hit, &Callable, arguments);
	}

}
