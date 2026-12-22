#include "stpch.h"
#include "Core/Window.h"

#if defined(LNX_PLATFORM_WINDOWS) || defined(LNX_PLATFORM_LINUX)   // GLFW: the same window on both
	#include "Platform/Windows/WindowsWindow.h"
#endif

namespace Lunex {
	Scope<Window> Window::Create(const WindowProps& props) {
	#if defined(LNX_PLATFORM_WINDOWS) || defined(LNX_PLATFORM_LINUX)
		return CreateScope<WindowsWindow>(props);
	#else
		LNX_CORE_ASSERT(false, "Unknown platform!");
		return nullptr;
	#endif
	}
}