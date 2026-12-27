#include "stpch.h"
#include "TraceStages.h"

#include "Renderer/Quality.h"
#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "RHI/Vulkan/Ngx/NgxRuntime.h"

#include <algorithm>

namespace Lunex::PathTrace::Stages {

	namespace {

		// Of everything that changes the image: the same as last frame means the image is still
		uint64_t FrameState(const FrameContext& fc, const SceneInstances& scene, bool caustics) {
			const PathTraceInput& in = fc.In;
			uint64_t state = LightingState(fc, scene);
			state = Hash(state, in.Projection * in.ViewMatrix);
			for (float f : { in.LensRadius, in.FocusDistance, static_cast<float>(in.Blades), caustics ? 1.0f : 0.0f }) state = Hash(state, f);
			return Hash(state, in.GasState);
		}

		// Reservoirs of the reused direct light: one per pixel, valid while the instances stay in their places of the list
		void EnsureReservoirs(FrameContext& fc, const SceneInstances& scene, bool reuse) {
			TraceView& v = fc.View;
			if (!reuse) { v.ReservoirsValid = false; return; }
			const VkDeviceSize size = static_cast<VkDeviceSize>(fc.In.Width) * fc.In.Height * 32;
			if (v.Reservoirs.Size < size) {
				Drop(v.Reservoirs);
				v.Reservoirs = MakeBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				v.ReservoirsValid = false;
			}
			// (they name instances by their place in the list)
			const uint64_t key = Hash(kHashSeed, scene.Ids.data(), scene.Ids.size() * sizeof(uint64_t));
			if (key != v.ReservoirIds) v.ReservoirsValid = false;
			v.ReservoirIds = key;
		}

		// Samples per round and records of the split paths: big, so never more than needed
		void SizeSplitPaths(FrameContext& fc, FramePlan& p) {
			TraceView& v = fc.View;
			const PathTracerConfig& cfg = fc.Cfg;
			FrameSlot& slot = fc.Slot;
			SplitPathBuffers& paths = fc.State.Paths;
			const uint32_t W = p.W, H = p.H, spp = p.Spp;
			// So many samples at once: two share more than one, four hardly more than two
			// (and in fewer rounds the tails of the passes are waited for fewer times: all that 320 MB of records allow)
			if (cfg.SplitBatch > 0) p.Batch = std::min(static_cast<uint32_t>(std::min(cfg.SplitBatch, 8)), spp);
			else {
				const uint32_t fit = std::clamp(static_cast<uint32_t>(320.0 * 1048576.0 / (static_cast<double>(W) * H * 40.0)), 2u, 8u), rounds = (spp + fit - 1) / fit;
				p.Batch = std::min((spp + rounds - 1) / rounds, 8u);
			}
			if (p.Packed) {
				// Only the paths that go on take room (216 bytes each): as many samples at once as that allows
				const double perSample = static_cast<double>(W) * H * std::max(v.GoOn, 0.02f) * 1.2 * 216.0;
				const uint32_t fit = std::clamp(static_cast<uint32_t>(std::min(kPathBudget / perSample, 8.0)), 2u, 8u), rounds = (spp + fit - 1) / fit;
				p.Batch = std::min((spp + rounds - 1) / rounds, 8u);
			}
			if (p.PerSample) p.Batch = 1;   // (every sample sees another point of the pixel)
			slot.Packed = p.Packed;
			slot.RoundSamples = p.Seconds ? static_cast<float>(W) * static_cast<float>(H) * static_cast<float>(spp - (spp - 1) / p.Batch * p.Batch) : 0.0f;
			const VkDeviceSize rays = p.Packed ? 0 : static_cast<VkDeviceSize>(W) * H * p.Batch;
			if (p.Adaptive) p.Extra = static_cast<VkDeviceSize>(static_cast<double>(W) * H * std::min(cfg.AdaptiveSamples * 1.25f + 0.05f, static_cast<float>(p.MostMore)));
			if (p.Seconds) {
				const VkDeviceSize step = std::max<VkDeviceSize>(static_cast<VkDeviceSize>(W) * H / 16, 1);
				const double round = static_cast<double>(W) * H * p.Batch;
				p.Extra += (static_cast<VkDeviceSize>(p.Packed ? round * v.GoOn * 1.15 : v.SecondPaths * 1.15) + step - 1) / step * step;
				if (p.Packed) p.Extra = std::max(p.Extra, step * 2);
				if (p.Waves > 0) p.WaveHits = std::min((static_cast<VkDeviceSize>(p.Packed ? round * v.GoOn * 1.1 : v.WaveHits * 1.15) + step - 1) / step * step + step / 4, static_cast<VkDeviceSize>(kPathBudget / 168.0));   // (the rest, in the loop)
				if (cfg.SplitJobs) p.Jobs = (static_cast<VkDeviceSize>(v.LightJobs * 1.2f) + step - 1) / step * step + step / 4;
				if (p.Chain) p.Ways = (static_cast<VkDeviceSize>(v.Ways * 1.15f) + step - 1) / step * step + step / 4;
			}
			paths.FitRecords((rays + p.Extra + p.Ways) * 40);
			const VkDeviceSize pixels = static_cast<VkDeviceSize>(W) * H, queue = 240 + (rays + p.Extra + pixels * 3 + (p.Adaptive || p.Seconds ? pixels * 2 + p.Extra * 2 : 0) + (p.Seconds ? pixels * 4 + p.Jobs * 13 : 0) + (p.One ? kOneThreads * 16 : 0) + (p.Waves > 0 ? pixels + p.WaveHits * (3 + 16) : 0)) * 4;
			if (p.Shade) paths.FitVisible((pixels + p.WaveHits) * 92);
			paths.FitQueue(queue);
		}

	}

	namespace {
		// DLSS ray reconstruction denoises this frame (the debug views show the Lunex filter's buffers)
		bool UsesRayReconstruction(const PathTracerConfig& cfg) {
			return cfg.Denoise && cfg.Denoiser == 1 && cfg.DebugView == 0 && RHI::Vk::Ngx::IsRayReconstructionAvailable();
		}
	}

	FramePlan StartPlan(FrameContext& fc) {
		const PathTracerConfig& cfg = fc.Cfg;
		TraceView& v = fc.View;
		FramePlan p;
		p.Caustics = cfg.Caustics && fc.IsPerspective();
		const float quality = Quality::Get().TracedResolution;
		const float scale = std::clamp(cfg.RenderScale * quality, 0.25f, 1.0f), movingScale = std::clamp(cfg.MovingScale * quality, 0.25f, 1.0f);
		p.Reconstruct = UsesRayReconstruction(cfg);
		if (!p.Reconstruct) v.ReconstructionFailed = false;
		v.EnsureImages(fc.In.Width, fc.In.Height, !p.Reconstruct || v.ReconstructionFailed);
		// Fewer rays while something moves; the temporal upsampling brings the resolution back
		p.LowRes = cfg.Denoise && cfg.DebugView < 9 && movingScale < scale && v.StillFrames < 3;
		p.TracedScale = p.LowRes ? movingScale : scale;
		p.W = std::max(1u, static_cast<uint32_t>(fc.In.Width * p.TracedScale + 0.5f));
		p.H = std::max(1u, static_cast<uint32_t>(fc.In.Height * p.TracedScale + 0.5f));
		// Ray reconstruction: its quality mode sets the traced size (one size: it does not follow resolution changes)
		if (p.Reconstruct) {
			p.DlssMode = Quality::UpscaleMode(cfg.DlssQuality, quality);
			RHI::Vk::Ngx::GetDlssRenderSize(fc.In.Width, fc.In.Height, static_cast<RHI::Vk::Ngx::DlssQuality>(p.DlssMode), p.W, p.H);
			p.W = std::clamp(p.W, 1u, fc.In.Width);
			p.H = std::clamp(p.H, 1u, fc.In.Height);
			p.LowRes = false;
			p.TracedScale = static_cast<float>(p.W) / static_cast<float>(fc.In.Width);
		}
		if (v.TracedW != p.W || v.TracedH != p.H) {
			v.HistoryValid = false;
			v.Accumulated = 0;
			v.TracedW = p.W;
			v.TracedH = p.H;
		}
		if (v.LastTick + 4 * kMaxViews < fc.State.Tick) v.HistoryValid = v.TaaValid = false;
		v.LastTick = fc.State.Tick;
		return p;
	}

	uint64_t LightingState(const FrameContext& fc, const SceneInstances& scene) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& c = fc.Cfg;
		uint64_t state = scene.State;
		state = Hash(state, in.LightsData, in.LightsSize);
		state = Hash(state, in.MaterialsData, in.MaterialsSize);
		state = Hash(state, in.Environment ? in.Environment->GetSerial() : 0ull);
		for (float f : { in.EnvIntensity, in.EnvRotation, in.EmissiveIntensity, in.EmissiveLighting ? 1.0f : 0.0f, in.DrawSky ? 1.0f : 0.0f }) state = Hash(state, f);
		for (float p : scene.Emissive.Power) state = Hash(state, p);
		for (float f : { static_cast<float>(c.MaxBounces), static_cast<float>(c.RealtimeBounces), static_cast<float>(c.SamplesPerPixel), c.ClampIndirect, c.TintedShadows ? 1.0f : 0.0f, c.SunAngle, c.LightRadius, static_cast<float>(c.DebugView), c.Denoise ? 1.0f : 0.0f, static_cast<float>(c.CausticPhotons), c.CausticRadius, c.CausticLimit }) state = Hash(state, f);
		return state;
	}

	void PlanFrame(FrameContext& fc, const SceneInstances& scene, FramePlan& p) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& cfg = fc.Cfg;
		TracerState& r = fc.State;
		TraceView& v = fc.View;
		FrameSlot& slot = fc.Slot;
		const bool perspective = fc.IsPerspective();

		// ---- Did anything change? ----
		const uint64_t state = FrameState(fc, scene, p.Caustics);
		p.Still = state == v.StateHash;
		v.StateHash = state;
		v.StillFrames = p.Still ? v.StillFrames + 1 : 0;
		p.Lens = in.LensRadius > 0.0f;
		p.Debug = cfg.DebugView > 0 && cfg.DebugView < 9;      // of the traced surfaces: no filter
		p.Buffers = cfg.DebugView >= 9;                         // of the filter itself
		// With a lens: a few frames for the filter first (it needs pinhole images), then the real blur
		// (ray reconstruction keeps its own history: the frames go on to it; it stops after as many samples)
		p.Accumulate = !p.LowRes && !p.Reconstruct && cfg.Progressive && !p.Debug && !p.Buffers && v.StillFrames >= (p.Lens && cfg.Denoise ? 12u : 1u);
		if (!p.Accumulate) v.Accumulated = 0;
		p.Spp = static_cast<uint32_t>(std::clamp(cfg.SamplesPerPixel, 1, 16));
		const uint32_t maxSamples = static_cast<uint32_t>(std::max(cfg.MaxSamples, 16));
		p.Done = p.Accumulate ? v.Accumulated >= maxSamples : p.Reconstruct && cfg.Progressive && v.StillFrames * p.Spp >= maxSamples;
		p.UseCache = cfg.RadianceCache && (!cfg.CacheAuto || !r.Cache.IsResting(r.Tick)) && (!p.Accumulate || cfg.CacheWhenStill) && perspective;
		p.Through = cfg.FilterThrough && cfg.Denoise && !p.Accumulate && cfg.DebugView == 0 && perspective;
		p.Direct = cfg.FilterDirect && cfg.Denoise && !p.Accumulate && !p.Debug && in.PunctualCount > 0 && perspective;
		p.Reuse = cfg.ReuseDirect && cfg.Denoise && !p.Accumulate && !p.Debug && perspective &&
			((scene.EmissiveCount > 0 && in.EmissiveLighting) || (in.Environment && in.EnvIntensity > 0.0f && r.Environment.GetIntegral() > 0.0f));
		EnsureReservoirs(fc, scene, p.Reuse);

		// First surfaces, bounces and what is left to shade in passes of their own
		const TracerPipelines& pipes = r.Pipelines;
		p.LensTrace = p.Lens && (p.Accumulate || !cfg.Denoise);
		const bool canSplit = cfg.SplitPaths && !p.Debug && pipes.BouncePipe && pipes.FinishPipe && Ext.CmdTraceIndirect && VulkanContext::Get().HasTraceIndirect();
		// Air of the world, in real time: the paths cross it from the first surface on, a pass after them up to it. An image
		// that converges (and the lens without a filter) is traced by the general path, that has all of it.
		// The same for the local volumes: the pass marches those in front of the first surface, and the paths that turn in
		// them later go on in the loop
		const bool media = in.Medium.Enabled || in.VolumeCount > 0;
		p.Split = canSplit && (!media || (!p.Accumulate && !p.LensTrace));
		p.Air = p.Split && media;
		if (canSplit && !p.Split && !p.Accumulate && !r.SlowPathTold) {
			r.SlowPathTold = true;
			LNX_LOG_WARN("Path tracer: a lens without the denoiser in a scene with a World Volume or local volumes: every path goes through the general ray generation shader, several times slower than the split passes (told once)");
		}
		p.Shade = p.Split && cfg.SplitShare && pipes.ShadePipe;       // visible surfaces apart, their samples shaded in compute
		p.PerSample = p.Accumulate || (p.Lens && !cfg.Denoise);
		// More paths where the history is short or noisy
		const uint32_t most = static_cast<uint32_t>(std::clamp(cfg.AdaptiveMax, 1, 16));
		p.MostMore = most > p.Spp ? std::min(most - p.Spp, 3u) : 0u;   // (two bits)
		p.Adaptive = p.Shade && !p.Reconstruct && cfg.AdaptiveSamples > 0.0f && p.MostMore > 0 && !p.PerSample && cfg.Denoise && cfg.FilterTemporal && cfg.FilterVersion >= 2 && v.SecondFilter && pipes.BounceMorePipe && p.Spp <= 2 && cfg.SplitBatch == 0;
		// The second paths of glass go on in the split passes too: as many records as they needed lately
		p.Seconds = p.Shade && cfg.SplitSeconds && !p.PerSample && !p.Accumulate;
		slot.Adapted = p.Adaptive && !p.Done ? std::min(cfg.AdaptiveSamples, static_cast<float>(p.MostMore)) : 0.0f;
		p.Chain = p.Seconds && cfg.SplitChain && cfg.FilterThrough && cfg.DebugView == 0 && v.Ways >= 1.0f;
		p.One = p.Seconds && cfg.SplitOne && !p.Adaptive && pipes.SplitArgsPipe;
		p.Waves = p.Seconds && pipes.BounceWavePipe && pipes.ShadeHitPipe ? static_cast<uint32_t>(std::clamp(cfg.SplitWaves, 0, 4)) : 0u;
		// (where most paths go on there is nothing to save: a record per sample, traced apart)
		if (v.GoOn > 0.45f) v.ManyGoOn = true;
		else if (v.GoOn < 0.35f) v.ManyGoOn = false;
		p.Packed = p.Seconds && cfg.SplitInline && !v.ManyGoOn && !p.Adaptive && pipes.BounceMorePipe && cfg.SplitBatch == 0;
		slot.Seconds = p.Seconds && !p.Done;
		slot.CacheUsed = p.UseCache && !p.Done;
		slot.AdaptedPixels = static_cast<float>(p.W) * static_cast<float>(p.H);
		if (p.Split) SizeSplitPaths(fc, p);
	}

}
