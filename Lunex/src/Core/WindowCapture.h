#pragma once

#include <cstdint>
#include <vector>

struct GLFWwindow;

namespace Lunex {

	// What a window shows right now, as top-down RGBA (alpha 255): Win32 PrintWindow (also Vulkan
	// swap chains) or X11 XGetImage. False when the window has no size or cannot be read.
	bool CaptureWindow(GLFWwindow* window, int& width, int& height, std::vector<uint8_t>& rgba);

}
