#include "stpch.h"
#include "Utils/PlatformUtils.h"

#ifndef _WIN32

#include "Core/Application.h"
#include "Core/Platform.h"

#include <GLFW/glfw3.h>

#include <array>
#include <cstdio>
#include <unistd.h>

// File dialogs through zenity (GNOME, and most desktops) or kdialog (KDE): what a GLFW program
// without a toolkit can use. Filters come in the Windows form "Name\0*.a;*.b\0...\0".

namespace Lunex {

	namespace {
		std::string Quote(const std::string& s) {
			std::string out = "'";
			for (char c : s) { if (c == '\'') out += "'\\''"; else out += c; }
			return out + "'";
		}

		bool Has(const char* tool) {
			const std::string probe = std::string("command -v ") + tool + " >/dev/null 2>&1";
			return std::system(probe.c_str()) == 0;
		}

		// "Name\0*.a;*.b\0" pairs
		std::vector<std::pair<std::string, std::string>> Filters(const char* filter) {
			std::vector<std::pair<std::string, std::string>> out;
			if (!filter) return out;
			const char* p = filter;
			while (*p) {
				std::string name = p;
				p += name.size() + 1;
				if (!*p) break;
				std::string patterns = p;
				p += patterns.size() + 1;
				for (char& c : patterns) if (c == ';') c = ' ';
				out.emplace_back(name, patterns);
			}
			return out;
		}

		std::vector<std::string> Run(const std::string& command, char separator) {
			std::vector<std::string> results;
			FILE* pipe = Platform::OpenPipe(command + " 2>/dev/null");
			if (!pipe) return results;
			std::string output;
			std::array<char, 4096> buffer{};
			while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe)) output += buffer.data();
			Platform::ClosePipe(pipe);
			while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
			size_t at = 0;
			while (at <= output.size() && !output.empty()) {
				const size_t next = output.find(separator, at);
				const std::string item = output.substr(at, next == std::string::npos ? std::string::npos : next - at);
				if (!item.empty()) results.push_back(item);
				if (next == std::string::npos) break;
				at = next + 1;
			}
			return results;
		}

		enum class Mode { Open, OpenMany, Save, Folder };

		std::vector<std::string> Dialog(Mode mode, const char* filter, const char* title) {
			const auto filters = Filters(filter);
			if (Has("zenity")) {
				std::string cmd = "zenity --file-selection";
				if (mode == Mode::OpenMany) cmd += " --multiple --separator='\n'";
				if (mode == Mode::Save) cmd += " --save --confirm-overwrite";
				if (mode == Mode::Folder) cmd += " --directory";
				if (title) cmd += " --title=" + Quote(title);
				for (const auto& [name, patterns] : filters) cmd += " --file-filter=" + Quote(name + " | " + patterns);
				return Run(cmd, '\n');
			}
			if (Has("kdialog")) {
				std::string patterns;
				for (const auto& [name, pattern] : filters) patterns += (patterns.empty() ? "" : "\n") + name + " (" + pattern + ")";
				std::string cmd = "kdialog";
				if (title) cmd += " --title " + Quote(title);
				switch (mode) {
				case Mode::Open: cmd += " --getopenfilename . " + Quote(patterns); break;
				case Mode::OpenMany: cmd += " --getopenfilename . " + Quote(patterns) + " --multiple --separate-output"; break;
				case Mode::Save: cmd += " --getsavefilename . " + Quote(patterns); break;
				case Mode::Folder: cmd += " --getexistingdirectory ."; break;
				}
				return Run(cmd, '\n');
			}
			LNX_LOG_WARN("No file dialog available: install zenity or kdialog");
			return {};
		}

		std::string First(const std::vector<std::string>& items) { return items.empty() ? std::string() : items.front(); }
	}

	std::string FileDialogs::OpenFile(const char* filter) { return First(Dialog(Mode::Open, filter, nullptr)); }
	std::vector<std::string> FileDialogs::OpenFiles(const char* filter, const char* title) { return Dialog(Mode::OpenMany, filter, title); }
	std::string FileDialogs::SaveFile(const char* filter) { return First(Dialog(Mode::Save, filter, nullptr)); }
	std::string FileDialogs::SelectFolder() { return First(Dialog(Mode::Folder, nullptr, nullptr)); }

	WindowPlacement GetMainWindowPlacement() {
		WindowPlacement p;
		GLFWwindow* window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		glfwGetWindowPos(window, &p.X, &p.Y);
		glfwGetWindowSize(window, &p.Width, &p.Height);
		p.Maximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
		return p;
	}

	void SetMainWindowPlacement(const WindowPlacement& p) {
		GLFWwindow* window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		if (p.Maximized) { glfwMaximizeWindow(window); return; }
		if (p.Width <= 0 || p.Height <= 0) return;
		glfwSetWindowPos(window, p.X, p.Y);
		glfwSetWindowSize(window, p.Width, p.Height);
	}

	void KeepFullSpeedInBackground() {}   // (nothing slows it down)

	bool RestartApplication(const std::vector<std::string>& args) {
		const std::string exe = Platform::ExecutablePath().string();
		if (exe.empty()) return false;
		const pid_t child = fork();
		if (child < 0) return false;
		if (child == 0) {
			std::vector<char*> argv;
			argv.push_back(const_cast<char*>(exe.c_str()));
			for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
			argv.push_back(nullptr);
			execv(exe.c_str(), argv.data());
			_exit(127);
		}
		return true;
	}

}

#endif
