#include "stpch.h"
#include "TraceStages.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::PathTrace::Stages {

	namespace {

		// Every compute pass of the filter writes what the next one reads
		void FilterBarrier(VkCommandBuffer cmd) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
				VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		}

		struct FilterPass {
			const FrameContext& Fc;
			ComputePush Push{};
			// Over the traced size, followed by a barrier
			void Dispatch(VkPipeline pipeline, uint32_t groupsX, uint32_t groupsY) {
				vkCmdBindPipeline(Fc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
				vkCmdPushConstants(Fc.Cmd, Fc.State.Pipelines.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push), &Push);
				vkCmdDispatch(Fc.Cmd, groupsX, groupsY, 1);
				FilterBarrier(Fc.Cmd);
			}
		};

		// How much of the accumulated image is shown
		float AccumulatedBlend(const FrameContext& fc, const FramePlan& p) {
			if (!p.Accumulate) return 0.0f;
			if (p.LensTrace) return fc.View.Accumulated >= 24 ? 1.0f : 0.0f;
			if (!fc.Cfg.Denoise) return 1.0f;
			const float t = std::clamp((static_cast<float>(fc.View.Accumulated) - 48.0f) / 208.0f, 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		}

		// Denoiser: anti-lag detection, temporal, direct light, wavelet passes. Returns the image it left (0 / 1)
		int Denoise(FrameContext& fc, const FramePlan& p, FilterPass& pass, int parity) {
			const PathTracerConfig& cfg = fc.Cfg;
			const TracerPipelines& pipes = fc.State.Pipelines;
			TraceView& v = fc.View;
			const uint32_t W = p.W, H = p.H;
			const uint32_t gx = (W + 7) / 8, gy = (H + 7) / 8;
			const int passes = cfg.FilterSpatial ? std::clamp(cfg.FilterPasses, 1, 6) : 0;
			const bool second = cfg.FilterVersion >= 2 && passes > 0 && !cfg.FilterWide && pipes.HasSecondFilter();
			// (each version of the filter keeps its own images)
			if (v.SecondFilter != second) v.HistoryValid = false;
			v.SecondFilter = second;
			// With more paths per frame a shorter history has the same noise and follows changes better
			const int history = std::clamp(static_cast<int>(static_cast<float>(cfg.HistoryFrames) / std::sqrt(static_cast<float>(p.Spp)) + 0.5f), std::min(cfg.HistoryFrames, 4), 100);
			pass.Push.A = glm::ivec4(parity, v.HistoryValid ? 1 : 0, std::max(history, 1), std::max(history, 1));
			if (cfg.AntiLag && cfg.FilterTemporal && v.HistoryValid) {
				pass.Dispatch(second ? pipes.Detect2Pipe : pipes.DetectPipe, (W / 2 + 7) / 8, (H / 2 + 7) / 8);
				fc.Stamp(kFilterTimes);
				// (same push constants)
				if (!second) {
					vkCmdBindPipeline(fc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipes.DetectTilesPipe);
					vkCmdDispatch(fc.Cmd, (W / 16 + 8) / 8, (H / 16 + 8) / 8, 1);
				}
				else {
					vkCmdBindPipeline(fc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipes.DetectSumPipe);
					vkCmdDispatch(fc.Cmd, (W / 2 + 7) / 8, (H / 2 + 7) / 8, 1);
				}
				FilterBarrier(fc.Cmd);
			}
			else fc.Stamp(kFilterTimes);
			fc.Stamp(kFilterTimes + 1);
			pass.Dispatch(second ? pipes.Temporal2Pipe : pipes.TemporalPipe, gx, gy);
			fc.Stamp(kFilterTimes + 2);
			if (p.Direct) pass.Dispatch(second ? pipes.Direct2Pipe : pipes.DirectPipe, gx, gy);
			fc.Stamp(6);
			int src = 0;
			pass.Push.B = glm::vec4(cfg.FilterWide ? 2.0f : 1.0f, 0.0f, 0.0f, 0.0f);
			for (int i = 0; i < passes; i++) {
				pass.Push.A = glm::ivec4(parity, 1 << i, src, i == 0 ? 1 : 0);
				pass.Dispatch(second ? pipes.Atrous2Pipe[std::min(i, 3)] : pipes.AtrousPipe, gx, gy);
				src = 1 - src;
				fc.Stamp(kFilterTimes + 3 + static_cast<uint32_t>(i));
			}
			for (int i = passes; i < 6; i++) fc.Stamp(kFilterTimes + 3 + static_cast<uint32_t>(i));
			fc.Slot.Filtered = true;
			return src;
		}

		// Composition and resolve of the image as it was traced (no denoiser)
		void ComposeNoisy(FrameContext& fc, const FramePlan& p, FilterPass& pass, int parity) {
			pass.Push.A = glm::ivec4(parity, -1, 0, 0);
			pass.Push.B = glm::vec4(0.0f);
			pass.Dispatch(fc.State.Pipelines.CompositePipe, (p.W + 7) / 8, (p.H + 7) / 8);
			pass.Dispatch(fc.State.Pipelines.ResolvePipe, (fc.In.Width + 7) / 8, (fc.In.Height + 7) / 8);
		}

		// DLSS ray reconstruction in place of the filter, the composition and the resolve: its guides at the
		// traced size (dlss/guides.comp), the denoised image at the output size, its bloom alpha. False: it
		// cannot run (nothing was recorded)
		bool Reconstruct(FrameContext& fc, const FramePlan& p, const GPUFrame& f, FilterPass& pass, int parity) {
			namespace Ngx = RHI::Vk::Ngx;
			const TracerPipelines& pipes = fc.State.Pipelines;
			TraceView& v = fc.View;
			const VkCommandBuffer cmd = fc.Cmd;
			const auto quality = static_cast<Ngx::DlssQuality>(p.DlssMode);
			if (!pipes.HasReconstruction() || !v.Reconstruction.Ensure(cmd, p.W, p.H, fc.In.Width, fc.In.Height, quality)) return false;
			pass.Dispatch(pipes.ReconstructGuidesPipe, (p.W + 7) / 8, (p.H + 7) / 8);
			fc.Stamp(6);

			Ref<VulkanTexture2D>* images = v.Images;
			const Image reads[] = { RrColor, RrDiffuseAlbedo, RrSpecularAlbedo, RrNormals, RrDepth, Motion };
			for (Image i : reads) images[i]->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			Ngx::RayReconstructionInputs in;
			in.Color = Ngx::DlssImage::Of(*images[RrColor]);
			in.DiffuseAlbedo = Ngx::DlssImage::Of(*images[RrDiffuseAlbedo]);
			in.SpecularAlbedo = Ngx::DlssImage::Of(*images[RrSpecularAlbedo]);
			in.Normals = Ngx::DlssImage::Of(*images[RrNormals]);
			in.Depth = Ngx::DlssImage::Of(*images[RrDepth]);
			in.Motion = Ngx::DlssImage::Of(*images[Motion]);
			in.Output = Ngx::DlssImage::Of(*images[Out]);
			in.RenderWidth = p.W;
			in.RenderHeight = p.H;
			// The samples were taken at the pixel center + F.Jitter: the image moved the other way
			in.JitterX = -f.Jitter.x;
			in.JitterY = -f.Jitter.y;
			// Motion = last frame's uv - this frame's: times the traced size, pixels towards last frame
			in.MotionScaleX = static_cast<float>(p.W);
			in.MotionScaleY = static_cast<float>(p.H);
			in.WorldToView = glm::value_ptr(f.View);
			in.ViewToClip = glm::value_ptr(f.Proj);
			in.Reset = !v.ReconstructionValid;
			const bool done = v.Reconstruction.Evaluate(cmd, in);
			for (Image i : reads) images[i]->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
			fc.Stamp(7);
			if (done) pass.Dispatch(pipes.ReconstructFinishPipe, (fc.In.Width + 7) / 8, (fc.In.Height + 7) / 8);
			else ComposeNoisy(fc, p, pass, parity);
			v.ReconstructionValid = done;
			v.HistoryValid = v.TaaValid = false;
			fc.Stamp(8);
			return true;
		}

	}

	float FilterImage(FrameContext& fc, const FramePlan& p, const GPUFrame& f) {
		const PathTracerConfig& cfg = fc.Cfg;
		const TracerPipelines& pipes = fc.State.Pipelines;
		TraceView& v = fc.View;
		const VkCommandBuffer cmd = fc.Cmd;
		if (p.Done) { fc.Stamp(3); fc.Stamp(4); }
		fc.Stamp(5);
		const float blend = AccumulatedBlend(fc, p);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipes.Layout, 0, 2, fc.Sets, 0, nullptr);
		if (p.Done) { fc.Stamp(6); fc.Stamp(7); fc.Stamp(8); return blend; }

		FilterPass pass{ fc };
		const int parity = static_cast<int>(v.FrameIndex & 1);
		// While the lens is being accumulated the filtered pinhole image stays on screen
		const bool frozen = p.LensTrace && p.Accumulate;
		FilterBarrier(cmd);
		if (p.Reconstruct && Reconstruct(fc, p, f, pass, parity)) return 0.0f;
		// (the Lunex filter: ray reconstruction starts again when it is back)
		v.ReconstructionValid = false;
		if (p.Reconstruct) v.ReconstructionFailed = true;   // (its images are there from the next frame on)
		if (!p.Reconstruct) v.Reconstruction.Release();
		// (also under the converged image: the filter has its history ready when something moves)
		const bool denoise = cfg.Denoise && !p.Debug && !frozen;
		int filtered = -1;
		if (denoise) filtered = Denoise(fc, p, pass, parity);
		else fc.Stamp(6);
		fc.Stamp(7);
		if (!frozen || blend >= 1.0f) {
			pass.Push.A = glm::ivec4(parity, filtered, v.TaaValid && cfg.Denoise ? 1 : 0, 0);
			pass.Push.B = glm::vec4(blend, p.Debug ? 1.0f : 0.0f, 0.0f, 0.0f);
			pass.Dispatch(pipes.CompositePipe, (p.W + 7) / 8, (p.H + 7) / 8);
			fc.Stamp(kFilterTimes + 9);
			fc.Slot.Composed = true;
			// To the output size
			pass.Dispatch(pipes.ResolvePipe, (fc.In.Width + 7) / 8, (fc.In.Height + 7) / 8);
			v.TaaValid = !p.Debug;
		}
		v.HistoryValid = denoise;
		fc.Stamp(8);
		return blend;
	}

	void TraversalProbes(FrameContext& fc, const FramePlan& p) {
		FrameSlot& slot = fc.Slot;
		const VkCommandBuffer cmd = fc.Cmd;
		slot.Probed = fc.Cfg.TraversalProbe && fc.State.Pipelines.ProbePipe && !p.Done;
		if (!slot.Probed) {
			for (uint32_t i = 9; i < 13; i++) fc.Stamp(i);
			return;
		}
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
		fc.BindCompute(fc.State.Pipelines.ProbePipe);
		// Camera rays, diffuse bounces, shadow rays (P.A.x); every instance (mask 0xFF)
		for (int i = 0; i < 3; i++) {
			fc.Stamp(9 + i);
			const ComputePush push{ glm::ivec4(i, 0xFF, 0, 0), glm::vec4(0.0f) };
			vkCmdPushConstants(cmd, fc.State.Pipelines.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, (p.W + 7) / 8, (p.H + 3) / 4, 1);
			FilterBarrier(cmd);
		}
		fc.Stamp(12);
	}

	void FinishFrame(FrameContext& fc, const SceneInstances& scene, const FramePlan& p, const GPUFrame& f, float blend) {
		TracerState& r = fc.State;
		TraceView& v = fc.View;
		v.LensResolved = p.LensTrace && (blend >= 1.0f || !fc.Cfg.Denoise);
		v.Images[Out]->Transition(fc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		v.Images[Aux]->Transition(fc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		v.PrevViewProj = f.ViewProj;
		v.PrevRay[0] = f.Ray0; v.PrevRay[1] = f.RayDX; v.PrevRay[2] = f.RayDY;
		v.PrevCamPos = fc.In.CameraPosition;
		r.Purge();
		if (!fc.IsMainView()) return;
		TracerStatistics& s = fc.Stats;
		s.PathBytes = r.Paths.GetBytes();
		s.Samples = v.Accumulated;
		s.Instances = scene.InstanceCount;
		s.Triangles = scene.Triangles;
		s.Emissive = scene.EmissiveCount;
		s.Materials = r.Materials.GetGroupCount();
		s.Compiling = r.Materials.GetPending();
		s.Blas = r.Structures.GetCount();
		s.BlasBytes = r.Structures.GetBytes();
		s.Reordering = r.LastArm > 0;
		s.Switches = r.Governors[0].Switches;
	}

}
