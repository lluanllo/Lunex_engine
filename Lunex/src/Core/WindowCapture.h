#pragma once

#include <cstdint>
#include <functional>
#include <vector>

struct GLFWwindow;

namespace Lunex {

	// What a window shows right now, as top-down RGBA (alpha 255): Win32 PrintWindow (also Vulkan
	// swap chains) or X11 XGetImage. False when the window has no size or cannot be read.
	bool CaptureWindow(GLFWwindow* window, int& width, int& height, std::vector<uint8_t>& rgba);

	// The frame that is being made, when it is ready (this one, before it ends): with Vulkan the engine's own image, without
	// what other programs draw over the window; else what the window shows now. `done` gets no pixels when it cannot be read
	void CaptureFrame(GLFWwindow* window, std::function<void(int width, int height, std::vector<uint8_t>&& rgba)> done);

}
