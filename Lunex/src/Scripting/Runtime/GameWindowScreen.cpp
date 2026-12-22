#include "stpch.h"
#include "GameWindow.h"

#include <GLFW/glfw3.h>

namespace Lunex::GameWindow {

	Screen QueryScreen() {
		Screen screen;
		GLFWmonitor* monitor = glfwGetPrimaryMonitor();
		if (!monitor) return screen;
		if (const GLFWvidmode* desktop = glfwGetVideoMode(monitor)) {
			screen.Width = desktop->width;
			screen.Height = desktop->height;
		}
		int count = 0;
		const GLFWvidmode* modes = glfwGetVideoModes(monitor, &count);
		for (int i = 0; i < count; i++) screen.Resolutions.emplace_back(modes[i].width, modes[i].height);
		// The same size comes once per refresh rate
		std::sort(screen.Resolutions.begin(), screen.Resolutions.end());
		screen.Resolutions.erase(std::unique(screen.Resolutions.begin(), screen.Resolutions.end()), screen.Resolutions.end());
		return screen;
	}

}
