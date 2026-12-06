#pragma once

/**
 * @file NgxRuntime.h
 * @brief NVIDIA NGX on the Vulkan device: the extensions it needs, its lazy initialization
 * and what DLSS super resolution can do on this system. Without the DLSS SDK in the build
 * (LNX_HAS_DLSS undefined) every query answers "not available".
 *
 * Order: RequestExtensions() before VulkanContext::Init, then anything else after it. NGX is
 * initialized the first time something asks (it loads the driver's DLLs) and shut down with
 * the context.
 */

#include <cstdint>
#include <string>

struct NVSDK_NGX_Parameter;

namespace Lunex::RHI::Vk::Ngx {

	// Output resolution / input resolution of each mode (DLAA renders at the output's size)
	enum class DlssQuality : int { DLAA = 0, Quality, Balanced, Performance, UltraPerformance };

	// Asks VulkanContext for the instance and device extensions DLSS needs
	void RequestExtensions();

	// True when DLSS super resolution can run (SDK built in, NVIDIA RTX GPU, recent driver)
	bool IsDlssAvailable();
	// Why it cannot (empty when it can)
	const std::string& GetDlssStatus();

	// Resolution DLSS renders at for an output of displayWidth x displayHeight
	bool GetDlssRenderSize(uint32_t displayWidth, uint32_t displayHeight, DlssQuality quality, uint32_t& width, uint32_t& height);

	class DlssFeature;

	namespace Detail {
		// Capability parameters of NGX (features are created and evaluated with them)
		NVSDK_NGX_Parameter* Parameters();
		bool IsRunning();
		// Features alive, released before NGX shuts down
		void Track(DlssFeature* feature);
		void Untrack(DlssFeature* feature);
	}

}
