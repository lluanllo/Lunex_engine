#include "stpch.h"
#include "TraceStages.h"

#include <algorithm>
#include <cmath>

namespace Lunex::PathTrace::Stages {

	namespace {

		// With or without invocation reordering: the governor measures both (main view), the others follow it
		int ChooseArm(FrameContext& fc, const SceneInstances& scene, const FramePlan& p) {
			TracerState& r = fc.State;
			int arm = 0;
			if (r.Materials.GetVariant(1).Pipeline) {
				ReorderGovernor& g = r.Governors[0];
				arm = 1;
				if (fc.Cfg.ReorderPolicy == 0 && fc.IsMainView()) {
					const uint64_t sceneKey = Hash(Hash(kHashSeed, p.W * 65536ull + p.H), static_cast<uint64_t>(std::log2(static_cast<double>(scene.Triangles) + 1.0)) * 64 + static_cast<uint64_t>(std::log2(scene.InstanceCount + 1.0)));
					if (g.Scene != sceneKey) g.Restart(sceneKey);
					arm = g.Choose(240, 8);
				}
				else if (fc.Cfg.ReorderPolicy == 0) arm = g.Arm;
			}
			if (fc.IsMainView()) {
				r.ArmAge = r.LastArm == arm ? r.ArmAge + 1 : 0;
				r.LastArm = arm;
				fc.Slot.Arm = arm;
				fc.Slot.ArmAge = r.ArmAge;
				fc.Slot.MegaPixels = static_cast<float>(p.W) * p.H * 1e-6f;
			}
			return arm;
		}

		// Photons from the lights to the casters
		void TracePhotons(FrameContext& fc, const PipelineVariant& a, const FramePlan& p, uint32_t photons) {
			const VkCommandBuffer cmd = fc.Cmd;
			const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
			if (p.Caustics) vkCmdFillBuffer(cmd, fc.Slot.Seen.Handle, 0, VK_WHOLE_SIZE, 0);
			if (photons > 0) {
				ShaderBarrier(cmd, rt, VK_PIPELINE_STAGE_2_TRANSFER_BIT);
				vkCmdFillBuffer(cmd, fc.State.Caustics.GetHeads().Handle, 0, VK_WHOLE_SIZE, 0);
			}
			if (p.Caustics) ShaderBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, rt);
			if (photons > 0) {
				a.Trace(cmd, a.RaygenCaustics, photons, 1, 1);
				ShaderBarrier(cmd, rt, rt);
				fc.State.Caustics.Filled(0);
			}
		}

		// What the paths found on every instance (casters), read by a later frame of this slot
		void CopySeen(FrameContext& fc, const SceneInstances& scene) {
			const VkCommandBuffer cmd = fc.Cmd;
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
			VkBufferCopy c{ 0, 0, std::max<VkDeviceSize>(scene.Ids.size() * 8, 8) };
			vkCmdCopyBuffer(cmd, fc.Slot.Seen.Handle, fc.Slot.SeenRead.Handle, 1, &c);
			fc.Slot.SeenIds = scene.Ids;
		}

		// Radiance cache: rays from one pixel in 25, then the voxels resolved
		void UpdateRadianceCache(FrameContext& fc, const PipelineVariant& a, const FramePlan& p) {
			const VkCommandBuffer cmd = fc.Cmd;
			const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, cs = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
			fc.State.Cache.ClearIfRequested(cmd);
			ShaderBarrier(cmd, cs | rt, rt);
			a.Trace(cmd, a.RaygenCache, (p.W + 4) / 5, (p.H + 4) / 5, 1);
			ShaderBarrier(cmd, rt, cs);
			fc.BindCompute(fc.State.Pipelines.CachePipe);
			vkCmdDispatch(cmd, kCacheEntries / 256, 1, 1);
			ShaderBarrier(cmd, cs, rt);
		}

	}

	void ShaderBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from, VkPipelineStageFlags2 to) {
		MemoryBarrier(cmd, from, from == VK_PIPELINE_STAGE_2_TRANSFER_BIT ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_SHADER_WRITE_BIT, to,
			to == VK_PIPELINE_STAGE_2_TRANSFER_BIT ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
	}

	void TracePaths(FrameContext& fc, SceneInstances& scene, const FramePlan& p, const GPUFrame& f, const CausticPlan& caustics) {
		TracerState& r = fc.State;
		const VkCommandBuffer cmd = fc.Cmd;
		const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
		fc.Stamp(2);
		if (r.Materials.IsCounting() || VulkanContext::Get().HasShaderClock()) {
			vkCmdFillBuffer(cmd, fc.Slot.Counters.Handle, 0, VK_WHOLE_SIZE, 0);
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, rt | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		}
		if (p.Done) return;

		const PipelineVariant& a = r.Materials.GetVariant(ChooseArm(fc, scene, p));
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, a.Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, r.Pipelines.Layout, 0, 2, fc.Sets, 0, nullptr);
		TracePhotons(fc, a, p, caustics.Photons);
		fc.Stamp(3);
		if (p.UseCache) UpdateRadianceCache(fc, a, p);
		else if (!fc.Cfg.RadianceCache) r.Cache.RequestClear();
		fc.Stamp(4);
		if (p.Split) TraceSplitPaths(fc, a, p, f);
		else { fc.Slot.Batches = 0; a.Trace(cmd, a.Raygen, p.W, p.H, 1); }
		if (p.Reuse) {
			ShaderBarrier(cmd, rt, rt);
			a.Trace(cmd, a.RaygenReuse, p.W, p.H, 1);
		}
		if (p.Direct) {
			ShaderBarrier(cmd, rt, rt);
			a.Trace(cmd, a.RaygenDirect, p.W, p.H, 1);
		}
		// Last: it dims what the passes above left at the visible surfaces
		if (p.Air) {
			ShaderBarrier(cmd, rt, rt);
			a.Trace(cmd, a.RaygenAir, p.W, p.H, 1);
		}
		if (p.Accumulate) fc.View.Accumulated += p.Spp;
		if (BakeMicromap(cmd, a, r.Pipelines.Layout, fc.Sets, scene.Bake, r.Structures)) fc.Stats.Micromaps++;
		if (p.Caustics) CopySeen(fc, scene);
	}

	void TraceRasterLight(FrameContext& fc, const SceneInstances& scene, const FramePlan& p, const GPUFrame& f, const CausticPlan& caustics,
		uint64_t photonKey, uint32_t raysPerPoint, uint32_t points) {
		TracerState& r = fc.State;
		const VkCommandBuffer cmd = fc.Cmd;
		const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, fragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		const PipelineVariant& a = r.Materials.GetVariant(r.Materials.GetVariant(1).Pipeline ? 1 : 0);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, a.Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, r.Pipelines.Layout, 0, 2, fc.Sets, 0, nullptr);
		if (p.Caustics && caustics.Photons > 0 && r.Caustics.Holds(photonKey)) {
			// Nothing changed since the map was traced (the photons are the same every frame): only the counts of what focuses light
			vkCmdFillBuffer(cmd, fc.Slot.Seen.Handle, 0, VK_WHOLE_SIZE, 0);
			ShaderBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, rt);
		}
		else if (p.Caustics) {
			// The raster of the last frame read the map
			MemoryBarrier(cmd, fragment, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_TRANSFER_BIT | rt, VK_ACCESS_2_NONE);
			r.Caustics.WriteParams(cmd, caustics.Photons > 0 ? glm::vec4(glm::vec3(f.Caustic), 0.0f) : glm::vec4(0.0f));
			TracePhotons(fc, a, p, caustics.Photons);
			if (caustics.Photons > 0) r.Caustics.Filled(photonKey);
			MemoryBarrier(cmd, rt | VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, fragment, VK_ACCESS_2_SHADER_READ_BIT);
		}
		if (points > 0) {
			a.Trace(cmd, a.RaygenProbe, raysPerPoint, points, 1);
			ShaderBarrier(cmd, rt, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
		}
		if (p.Caustics) CopySeen(fc, scene);
	}

	void CopyFeedback(FrameContext& fc, const FramePlan& p) {
		const VkCommandBuffer cmd = fc.Cmd;
		FrameSlot& slot = fc.Slot;
		if ((fc.State.Materials.IsCounting() || VulkanContext::Get().HasShaderClock()) && !p.Done) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
			VkBufferCopy c{ 0, 0, kCounters * 4 };
			vkCmdCopyBuffer(cmd, slot.Counters.Handle, slot.CountersRead.Handle, 1, &c);
			slot.CountersPending = true;
		}
		if (slot.Seconds || slot.Adapted > 0.0f) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
			VkBufferCopy c{ 0, 512, 240 };
			vkCmdCopyBuffer(cmd, fc.State.Paths.GetQueue().Handle, slot.CountersRead.Handle, 1, &c);
		}
	}

}
