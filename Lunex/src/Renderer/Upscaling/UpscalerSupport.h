#pragma once

/**
 * @file UpscalerSupport.h
 * @brief What the upscalers can do on this system, for settings panels (no backend headers).
 */

#include <string>

namespace Lunex::Upscaling {

	// DLSS super resolution can run (Vulkan renderer, SDK in the build, NVIDIA RTX GPU, recent driver)
	bool IsDlssAvailable();
	// Why it cannot (empty when it can)
	std::string GetDlssStatus();

	// DLSS ray reconstruction can run too (the path tracer's denoiser)
	bool IsRayReconstructionAvailable();
	std::string GetRayReconstructionStatus();

	// The quality modes, in the order of the settings (DlssQuality)
	inline const char* const UpscalerQualityNames[] = { "Full resolution", "Quality", "Balanced", "Performance", "Ultra Performance" };
	inline const char* const DlssQualityNames[] = { "DLAA (full resolution)", "Quality", "Balanced", "Performance", "Ultra Performance" };
	inline constexpr int DlssQualityCount = 5;
	inline constexpr const char* DlssQualityHelp = "Resolution of the image before DLSS rebuilds it at the viewport's: DLAA keeps the full resolution, "
		"Quality ~67%, Balanced ~58%, Performance 50%, Ultra Performance ~33% of each side";

}
