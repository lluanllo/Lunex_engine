#pragma once

/**
 * @file CaptureWriter.h
 * @brief Captures of the traced image (HDR, before post-processing) to a file: "PTIM", width,
 * height, RGBA half floats. Copied by the frame, written by a thread of its own once the frame is
 * done (it is megabytes, and the frame goes on).
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace Lunex::PathTrace {

	class CaptureWriter {
	public:
		// Records the copy of `image` (RGBA16F, w x h); written to `path` after the frame
		void Capture(VkCommandBuffer cmd, VulkanTexture2D& image, uint32_t w, uint32_t h, const std::string& path);
		// Frees what was written (wait: for every one to be)
		void Finish(bool wait);

	private:
		struct Job { Buf Buffer; std::thread Writer; std::atomic<bool> Done = false; };
		std::vector<std::unique_ptr<Job>> m_Jobs;
	};

}
