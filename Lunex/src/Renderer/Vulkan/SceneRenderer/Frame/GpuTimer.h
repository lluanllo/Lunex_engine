#pragma once

/**
 * @file GpuTimer.h
 * @brief GPU time of a view and of each group of its passes: a timestamp at the start and one after
 * each group (Mark, in RasterPass order), read when the same view slot comes back (its fence was
 * waited by then).
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <array>

namespace Lunex::VulkanScene {

	struct SceneResources;
	struct FrameResources;

	// Groups of passes of a frame, in the order they run
	enum class RasterPass : uint8_t {
		SunShadow, LocalShadows, TracedLight, Scene, Occlusion, Lighting, ScreenSpace, Water, Volume, Gas, Transparent, Particles, AntiAliasing, Effects, Bloom, Composite,
		Count
	};
	constexpr uint32_t kRasterPassCount = static_cast<uint32_t>(RasterPass::Count);
	constexpr uint32_t kTimerStamps = kRasterPassCount + 1;
	inline const char* RasterPassName(RasterPass p) {
		constexpr const char* kNames[kRasterPassCount] = { "sun_shadow", "local_shadows", "traced_light", "scene", "occlusion", "lighting", "screen_space", "water", "volume", "gas",
			"transparent", "particles", "anti_aliasing", "effects", "bloom", "composite" };
		return kNames[static_cast<uint32_t>(p)];
	}

	class GpuTimer {
	public:
		GpuTimer(SceneResources& resources, FrameResources& frame, uint32_t viewID);

		// Milliseconds of the previous use of this slot (-1 = none), and of each group into `passes`
		float ReadPrevious(std::array<float, kRasterPassCount>& passes);
		void Begin(VkCommandBuffer cmd);
		// After the passes of `pass` (every group once, in order)
		void Mark(VkCommandBuffer cmd, RasterPass pass);
		void End();

	private:
		SceneResources& m_Resources;
		FrameResources& m_Frame;
		uint32_t m_FirstQuery = 0;
	};

}
