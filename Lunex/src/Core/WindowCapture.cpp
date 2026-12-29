#include "stpch.h"
#include "Core/WindowCapture.h"

#include "RHI/Vulkan/VulkanContext.h"

#include <GLFW/glfw3.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xutil.h>
#endif

#include <utility>

// Its own file: windows.h and the X11 headers bring macros (None, Status, Bool...) that clash elsewhere

namespace Lunex {

	void CaptureFrame(GLFWwindow* window, std::function<void(int width, int height, std::vector<uint8_t>&& rgba)> done) {
		if (RHI::Vk::VulkanContext::IsActive() && RHI::Vk::VulkanContext::Get().IsFrameActive() && RHI::Vk::VulkanContext::Get().CaptureNextFrame(done)) return;
		int width = 0, height = 0;
		std::vector<uint8_t> rgba;
		if (!CaptureWindow(window, width, height, rgba)) { width = height = 0; rgba.clear(); }
		done(width, height, std::move(rgba));
	}

#ifdef _WIN32
	bool CaptureWindow(GLFWwindow* glfwWindow, int& width, int& height, std::vector<uint8_t>& rgba) {
		HWND window = glfwGetWin32Window(glfwWindow);
		RECT rect{};
		if (!window || !GetClientRect(window, &rect)) return false;
		width = rect.right - rect.left;
		height = rect.bottom - rect.top;
		if (width <= 0 || height <= 0) return false;

		HDC screen = GetDC(window);
		HDC memory = CreateCompatibleDC(screen);
		HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
		HGDIOBJ previous = SelectObject(memory, bitmap);
		// PW_CLIENTONLY | PW_RENDERFULLCONTENT: the composed image, also of Vulkan swap chains, even under other windows
		const bool printed = PrintWindow(window, memory, 0x1 | 0x2) != 0;

		BITMAPINFO info{};
		info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		info.bmiHeader.biWidth = width;
		info.bmiHeader.biHeight = -height;   // top-down
		info.bmiHeader.biPlanes = 1;
		info.bmiHeader.biBitCount = 32;
		info.bmiHeader.biCompression = BI_RGB;
		rgba.assign(static_cast<size_t>(width) * height * 4, 0);
		GetDIBits(memory, bitmap, 0, height, rgba.data(), &info, DIB_RGB_COLORS);
		for (size_t i = 0; i < rgba.size(); i += 4) {
			std::swap(rgba[i], rgba[i + 2]);   // BGRA -> RGBA
			rgba[i + 3] = 255;
		}
		SelectObject(memory, previous);
		DeleteObject(bitmap);
		DeleteDC(memory);
		ReleaseDC(window, screen);
		return printed;
	}
#else
	bool CaptureWindow(GLFWwindow* glfwWindow, int& width, int& height, std::vector<uint8_t>& rgba) {
		Display* display = glfwGetX11Display();
		const Window window = glfwGetX11Window(glfwWindow);
		if (!display || !window) return false;
		XWindowAttributes attributes{};
		if (!XGetWindowAttributes(display, window, &attributes)) return false;
		width = attributes.width;
		height = attributes.height;
		if (width <= 0 || height <= 0) return false;
		XImage* image = XGetImage(display, window, 0, 0, static_cast<unsigned>(width), static_cast<unsigned>(height), AllPlanes, ZPixmap);
		if (!image) return false;

		// Channel masks of the visual (usually 0xFF0000 / 0xFF00 / 0xFF)
		auto shiftOf = [](unsigned long mask) { int s = 0; while (mask && !(mask & 1)) { mask >>= 1; ++s; } return s; };
		const int rs = shiftOf(image->red_mask), gs = shiftOf(image->green_mask), bs = shiftOf(image->blue_mask);
		rgba.assign(static_cast<size_t>(width) * height * 4, 255);
		for (int y = 0; y < height; ++y) {
			for (int x = 0; x < width; ++x) {
				const unsigned long p = XGetPixel(image, x, y);
				uint8_t* out = &rgba[(static_cast<size_t>(y) * width + x) * 4];
				out[0] = static_cast<uint8_t>((p & image->red_mask) >> rs);
				out[1] = static_cast<uint8_t>((p & image->green_mask) >> gs);
				out[2] = static_cast<uint8_t>((p & image->blue_mask) >> bs);
			}
		}
		XDestroyImage(image);
		return true;
	}
#endif

}
