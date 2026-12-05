#include "stpch.h"
#include "TraceStages.h"

#include <algorithm>
#include <cmath>

namespace Lunex::PathTrace::Stages {

	namespace {

		// GPU time of every pass of the frame this slot recorded last (main view); the governor learns from it
		void ReadTimings(FrameContext& fc) {
			FrameSlot& slot = fc.Slot;
			TracerStatistics& s = fc.Stats;
			auto& ctx = VulkanContext::Get();
			const VkDevice dev = ctx.GetDevice();
			uint64_t t[kTimes] = {};
			if (!fc.IsMainView() || vkGetQueryPoolResults(dev, slot.Times, 0, kStageTimes, sizeof(t), t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
			const float k = ctx.GetProperties().limits.timestampPeriod * 1e-6f;
			float* ms[] = { &s.BlasMs, &s.TlasMs, &s.CausticsMs, &s.CacheMs, &s.TraceMs, &s.TemporalMs, &s.AtrousMs, &s.ResolveMs };
			for (uint32_t i = 0; i < 8; i++) *ms[i] = static_cast<float>(t[i + 1] - t[i]) * k;
			s.Arm = slot.Arm;
			for (float& x : s.StageMs) x = 0.0f;
			s.Batches = slot.Batches;
			uint64_t q[1 + 16 * kStages] = {};
			if (slot.Batches > 0 && vkGetQueryPoolResults(dev, slot.Times, kStageTimes, 1 + slot.Batches * kStages, sizeof(q), q, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
				for (uint32_t i = 0; i < slot.Batches * kStages; i++) s.StageMs[i % kStages] += static_cast<float>(q[i + 1] - q[i]) * k;
			for (float& x : s.FilterMs) x = 0.0f;
			uint64_t ft[10] = {};
			if (slot.Filtered && vkGetQueryPoolResults(dev, slot.Times, kFilterTimes, 9, sizeof(uint64_t) * 9, ft, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
				// detect, tiles and sums, temporal, direct light, wavelet passes
				s.FilterMs[0] = static_cast<float>(ft[0] - t[5]) * k;
				s.FilterMs[1] = static_cast<float>(ft[1] - ft[0]) * k;
				s.FilterMs[2] = static_cast<float>(ft[2] - ft[1]) * k;
				s.FilterMs[3] = static_cast<float>(t[6] - ft[2]) * k;
				for (int i = 0; i < 6; i++) s.FilterMs[4 + i] = static_cast<float>(ft[3 + i] - (i == 0 ? t[6] : ft[2 + i])) * k;
			}
			if (slot.Composed && vkGetQueryPoolResults(dev, slot.Times, kFilterTimes + 9, 1, sizeof(uint64_t), ft, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
				s.FilterMs[10] = static_cast<float>(ft[0] - t[7]) * k;
				s.FilterMs[11] = static_cast<float>(t[8] - ft[0]) * k;
			}
			if (slot.Probed) for (int i = 0; i < 3; i++) s.ProbeMs[i] = static_cast<float>(t[10 + i] - t[9 + i]) * k;
			ReorderGovernor& g = fc.State.Governors[0];
			if (slot.ArmAge > 1 && g.Skip == 0) g.Sample(slot.Arm, (s.TraceMs + s.CacheMs + s.CausticsMs) / std::max(slot.MegaPixels, 0.01f));
		}

		// Rays and ticks (CountRays / shader clock)
		void ReadCounters(FrameContext& fc) {
			FrameSlot& slot = fc.Slot;
			TracerStatistics& s = fc.Stats;
			const uint32_t* c = static_cast<const uint32_t*>(slot.CountersRead.Memory.Mapped);
			s.RadianceRays = c[0]; s.ShadowRays = c[1]; s.SubsurfaceRays = c[2]; s.Callables = c[3];
			for (uint32_t i = 0; i < 96; i++) s.Ticks[i] = c[32 + i];
			s.Paths = c[4]; s.Bounces = c[5]; s.SavedRays = c[6];
			slot.CountersPending = false;
		}

		// How many things the split passes made: the next sizes, and whether the radiance cache pays
		void ReadSplitCounters(FrameContext& fc) {
			FrameSlot& slot = fc.Slot;
			TraceView& v = fc.View;
			TracerStatistics& s = fc.Stats;
			const uint32_t* c = static_cast<const uint32_t*>(slot.CountersRead.Memory.Mapped) + 128;
			v.SecondPaths = std::max(static_cast<float>(c[15] - std::min(c[11], c[15])), v.SecondPaths * 0.98f);
			if (slot.RoundSamples > 0.0f) v.GoOn = std::max((slot.Packed ? static_cast<float>(c[15]) : static_cast<float>(std::max(c[59], c[0]))) / slot.RoundSamples, v.GoOn * 0.98f);   // (per pixel and sample)
			v.Ways = std::max(static_cast<float>(c[3]), v.Ways * 0.98f);   // (wanted, also what did not fit)
			if (fc.IsMainView() && slot.CacheUsed && s.Batches > 0) {
				// Rays that ended in it, each as long as the ones that did not take
				const float rounds = static_cast<float>(s.Batches), perRay = (s.StageMs[6] + s.StageMs[7]) / std::max(static_cast<float>(std::max(c[0], c[59])) * rounds, 1000.0f);
				const float gain = static_cast<float>(c[27]) * rounds * perRay - s.CacheMs;
				fc.State.Cache.Judge(gain, fc.Cfg.CacheAuto, fc.State.Tick);
			}
			v.WaveHits = std::max(static_cast<float>(c[59]), v.WaveHits * 0.98f);
			v.LightJobs = std::max(static_cast<float>(c[19]), v.LightJobs * 0.98f);
		}

	}

	void ReadPreviousFrame(FrameContext& fc) {
		FrameSlot& slot = fc.Slot;
		TraceView& v = fc.View;
		if (slot.TimesPending) ReadTimings(fc);
		if (slot.CountersPending && fc.IsMainView()) ReadCounters(fc);
		if (slot.Seconds && slot.CountersRead.Handle) ReadSplitCounters(fc);
		if (fc.IsMainView()) fc.Stats.MoreSamples = 0.0f;
		if (slot.Adapted > 0.0f && slot.CountersRead.Handle) {
			// The scale follows the number of paths that was asked for
			const float more = static_cast<float>(static_cast<const uint32_t*>(slot.CountersRead.Memory.Mapped)[128 + 11]) / std::max(slot.AdaptedPixels, 1.0f);
			if (fc.IsMainView()) fc.Stats.MoreSamples = more;
			v.AdaptScale = std::clamp(v.AdaptScale * std::clamp(std::sqrt(slot.Adapted / std::max(more, 1e-3f)), 0.8f, 1.25f), 1.0f, 1e6f);
		}
		if (!slot.SeenIds.empty() && slot.SeenRead.Handle) {
			fc.State.Caustics.Learn(slot.SeenIds, static_cast<const uint32_t*>(slot.SeenRead.Memory.Mapped));
			slot.SeenIds.clear();
		}
	}

	void BeginTimestamps(FrameContext& fc) {
		FrameSlot& slot = fc.Slot;
		slot.TimesPending = true;
		vkCmdResetQueryPool(fc.Cmd, slot.Times, 0, kTimes);
		slot.Batches = 0;
		slot.Filtered = slot.Composed = false;
		fc.Stamp(0);
	}

}
