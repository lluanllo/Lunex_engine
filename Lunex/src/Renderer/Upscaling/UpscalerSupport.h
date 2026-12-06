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

}
