#include "stpch.h"
#include "TraceStages.h"

#include <algorithm>

namespace Lunex::PathTrace::Stages {

	namespace {

		constexpr VkPipelineStageFlags2 kRT = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, kCS = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

		// Initial contents of the queue: the arguments of the indirect passes (x, y, z) and their counters
		constexpr uint32_t kQueueStart[60] = { 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0,
			0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0 };

		// Written by compute, read by ray tracing and compute and as indirect arguments
		void IndirectBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from) {
			MemoryBarrier(cmd, from, VK_ACCESS_2_SHADER_WRITE_BIT, kRT | kCS | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
				VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
		}

		void PushBatch(VkCommandBuffer cmd, VkPipelineLayout layout, const glm::ivec4& push) {
			vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(push), &push);
		}

		// Visible surfaces apart, their samples shaded in compute; the general path and what is left at the same time
		void ShadeVisible(FrameContext& fc, const PipelineVariant& a, const FramePlan& p, const glm::ivec4& push, bool first, uint32_t at) {
			const VkCommandBuffer cmd = fc.Cmd;
			const TracerPipelines& pipes = fc.State.Pipelines;
			const VkDeviceAddress queue = fc.State.Paths.GetQueue().Address;
			const auto indirect = [&] { MemoryBarrier(cmd, kCS, VK_ACCESS_2_SHADER_WRITE_BIT, kRT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT); };
			if (first || p.PerSample) {
				a.Trace(cmd, a.RaygenVisible, p.W, p.H, 1);
				IndirectBarrier(cmd, kRT);
				fc.Stamp(at);
				if (p.Chain) {
					a.TraceIndirect(cmd, a.RaygenChain, queue + 80);
					IndirectBarrier(cmd, kRT);
				}
			}
			else fc.Stamp(at);
			fc.Stamp(at + 1);
			// The general path and the pass that shades the rest have nothing in common but counters: at the same time.
			// (A few of its paths are very long: waiting for them alone, nothing else runs)
			if (p.One) {
				fc.BindCompute(pipes.SplitArgsPipe);
				vkCmdDispatch(cmd, 1, 1, 1);
				indirect();
				a.TraceIndirect(cmd, a.RaygenOne, queue + 128);
			}
			a.TraceIndirect(cmd, a.RaygenFirst, queue + (p.One ? 112 : 16));
			fc.Stamp(at + 2);
			fc.BindCompute(pipes.ShadeVariants[(p.Packed ? 1 : 0) + (p.Chain ? 0 : 2)]);
			vkCmdDispatch(cmd, (p.W + 7) / 8, (p.H + 7) / 8, 1);
			indirect();
			fc.Stamp(at + 3);
			if (p.Chain || p.Packed) {
				glm::ivec4 overflow = push;
				overflow.w += 131072;
				vkCmdPushConstants(cmd, pipes.Layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(overflow), &overflow);
				a.TraceIndirect(cmd, a.RaygenFirst, queue + 96);
				vkCmdPushConstants(cmd, pipes.Layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(push), &push);
			}
			a.TraceIndirect(cmd, a.RaygenRest, queue + 32);
			ShaderBarrier(cmd, kRT, kRT);
			if (p.Seconds) a.TraceIndirect(cmd, a.RaygenJobs, queue + 64);
		}

		// Waves: the hits of the paths that go on, shaded, their light jobs, bounced; two lists that take turns
		void TraceWaves(FrameContext& fc, const PipelineVariant& a, const FramePlan& p, const glm::ivec4& push) {
			const VkCommandBuffer cmd = fc.Cmd;
			const TracerPipelines& pipes = fc.State.Pipelines;
			const Buf& queue = fc.State.Paths.GetQueue();
			const auto all = [&] { IndirectBarrier(cmd, kRT | kCS); };
			const auto list = [&](VkPipeline pipeline, VkDeviceSize args) {
				fc.BindCompute(pipeline);
				vkCmdDispatchIndirect(cmd, queue.Handle, args);
			};
			for (uint32_t w = 0; w < p.Waves; w++) {
				const VkDeviceSize args = (w & 1) == 0 ? 144 : 176, other = (w & 1) == 0 ? 176 : 144;
				glm::ivec4 wave = push;
				wave.w += static_cast<int>(w) << 18;
				PushBatch(cmd, pipes.Layout, wave);
				if (w > 0) {
					// The lists of the wave before are free again
					MemoryBarrier(cmd, kRT | kCS | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
					vkCmdFillBuffer(cmd, queue.Handle, other, 4, 0);
					vkCmdFillBuffer(cmd, queue.Handle, other + 16, 4, 0);
					vkCmdFillBuffer(cmd, queue.Handle, 208, 4, 0);
					MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kRT | kCS | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
				}
				a.TraceIndirect(cmd, a.RaygenHit, queue.Address + args);
				all();
				list(pipes.ShadeHitPipe, args + 16);
				all();
				a.TraceIndirect(cmd, a.RaygenWaveJobs, queue.Address + 208);
				list(pipes.BounceWavePipe, args + 16);
				all();
			}
			PushBatch(cmd, pipes.Layout, push);
		}

	}

	void TraceSplitPaths(FrameContext& fc, const PipelineVariant& a, const FramePlan& p, const GPUFrame& f) {
		const VkCommandBuffer cmd = fc.Cmd;
		const TracerPipelines& pipes = fc.State.Pipelines;
		const Buf& queue = fc.State.Paths.GetQueue();
		FrameSlot& slot = fc.Slot;
		const uint32_t spp = p.Spp, batch = p.Batch;
		slot.Batches = 0;
		fc.Stamp(kStageTimes);
		for (uint32_t first = 0; first < spp; first += batch) {
			const uint32_t count = std::min(batch, spp - first), at = kStageTimes + 1 + slot.Batches * kStages;
			const glm::ivec4 push(static_cast<int>(first), static_cast<int>(count), first + count >= spp ? 1 : 0, (p.Packed ? 0 : static_cast<int>(batch)) + (p.Shade ? 65536 : 0));
			PushBatch(cmd, pipes.Layout, push);
			ShaderBarrier(cmd, kRT | kCS, VK_PIPELINE_STAGE_2_TRANSFER_BIT);
			// (how many ways through glass there are, and the pixels of the general path, stay for the whole frame)
			if (first == 0 || p.PerSample) vkCmdUpdateBuffer(cmd, queue.Handle, 0, sizeof(kQueueStart), kQueueStart);
			else {
				vkCmdUpdateBuffer(cmd, queue.Handle, 0, 12, kQueueStart);
				vkCmdUpdateBuffer(cmd, queue.Handle, 32, sizeof(kQueueStart) - 32, kQueueStart + 8);
			}
			ShaderBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, kRT | kCS);
			if (p.Shade) ShadeVisible(fc, a, p, push, first == 0, at);
			else {
				for (uint32_t i = 0; i < 3; i++) fc.Stamp(at + i);
				a.Trace(cmd, a.RaygenFirst, p.W, p.H, 1);
				fc.Stamp(at + 3);
			}
			MemoryBarrier(cmd, kRT, VK_ACCESS_2_SHADER_WRITE_BIT, kCS | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
			fc.Stamp(at + 4);
			if (!p.Packed) {
				fc.BindCompute(pipes.BouncePipe);
				vkCmdDispatch(cmd, (p.W + 7) / 8, (p.H + 3) / 4, count);
			}
			if (p.Adaptive || p.Seconds) {
				fc.BindCompute(pipes.BounceMorePipe);
				vkCmdDispatchIndirect(cmd, queue.Handle, 48);
			}
			MemoryBarrier(cmd, kCS, VK_ACCESS_2_SHADER_WRITE_BIT, kRT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
			fc.Stamp(at + 5);
			if (f.Adapt3.w > 0.0f) TraceWaves(fc, a, p, push);
			fc.Stamp(at + 6);
			a.TraceIndirect(cmd, a.RaygenNext, queue.Address);
			ShaderBarrier(cmd, kRT, kCS);
			fc.Stamp(at + 7);
			fc.BindCompute(pipes.FinishPipe);
			vkCmdDispatch(cmd, (p.W + 7) / 8, (p.H + 7) / 8, 1);
			ShaderBarrier(cmd, kCS, kRT | kCS);
			fc.Stamp(at + 8);
			slot.Batches++;
		}
	}

}
