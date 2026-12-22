#include "stpch.h"
#include "GameWindow.h"

#include <cctype>

namespace Lunex::GameWindow {

	namespace {
		constexpr const char* kPrefix = "Window.";
		constexpr int kMinSize = 320, kMaxSize = 16384;

		struct Data {
			State Now;
			Screen Monitor;
			bool Available = false;
			bool Changed = false, Geometry = false;
		};
		Data& D() { static Data data; return data; }

		SettingValue Number(int value) {
			SettingValue v;
			v.Count = 1;
			v.Numbers[0] = static_cast<float>(value);
			return v;
		}

		std::string Lower(std::string text) {
			for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return text;
		}

		void Touch(bool geometry) {
			D().Changed = true;
			D().Geometry = D().Geometry || geometry;
		}
	}

	void Begin(const State& state, const Screen& screen, bool available) { D() = { state, screen, available, false, false }; }

	const State& Current() { return D().Now; }

	bool TakeChange(Change& out) {
		Data& d = D();
		if (!d.Changed) return false;
		out = { d.Now, d.Geometry };
		d.Changed = d.Geometry = false;
		return true;
	}

	void SetFullscreen(bool fullscreen) {
		D().Now.Fullscreen = fullscreen;
		Touch(true);
	}

	bool Owns(const std::string& path) { return path.rfind(kPrefix, 0) == 0; }

	bool CanSet(const std::string& path) {
		return path == "Window.Mode" || path == "Window.Width" || path == "Window.Height" || path == "Window.VSync" || path == "Window.FrameRateLimit";
	}

	bool Get(const std::string& path, SettingValue& out) {
		const Data& d = D();
		out = {};
		if (path == "Window.Mode") out.Text = d.Now.Fullscreen ? "Fullscreen" : "Windowed";
		else if (path == "Window.Width") out = Number(d.Now.Width);
		else if (path == "Window.Height") out = Number(d.Now.Height);
		else if (path == "Window.VSync") out = Number(d.Now.VSync ? 1 : 0);
		else if (path == "Window.FrameRateLimit") out = Number(d.Now.FrameRateLimit);
		else if (path == "Window.Available") out = Number(d.Available ? 1 : 0);
		else if (path == "Window.DesktopWidth") out = Number(d.Monitor.Width);
		else if (path == "Window.DesktopHeight") out = Number(d.Monitor.Height);
		else if (path == "Window.Resolutions") {
			for (const auto& [width, height] : d.Monitor.Resolutions)
				out.Text += (out.Text.empty() ? "" : " ") + std::to_string(width) + "x" + std::to_string(height);
		}
		else return false;
		return true;
	}

	bool Set(const std::string& path, const SettingValue& value) {
		if (!CanSet(path)) return false;
		State& now = D().Now;
		if (path == "Window.Mode") {
			bool fullscreen;
			const std::string text = Lower(value.Text);
			if (value.Count == 1 && std::isfinite(value.Numbers[0])) fullscreen = value.Numbers[0] >= 0.5f;
			else if (value.Count == 0 && text == "fullscreen") fullscreen = true;
			else if (value.Count == 0 && text == "windowed") fullscreen = false;
			else return false;
			SetFullscreen(fullscreen);
			return true;
		}
		if (value.Count != 1 || !std::isfinite(value.Numbers[0])) return false;
		const float number = value.Numbers[0];
		if (path == "Window.Width" || path == "Window.Height") {
			if (number < kMinSize || number > kMaxSize) return false;
			(path == "Window.Width" ? now.Width : now.Height) = static_cast<int>(number);
			now.SizeChosen = true;
			Touch(true);
			return true;
		}
		if (path == "Window.VSync") now.VSync = number != 0.0f;
		else now.FrameRateLimit = number <= 0.0f ? 0 : static_cast<int>(std::clamp(number, 10.0f, 1000.0f));
		Touch(false);
		return true;
	}

	std::pair<int, int> FitSize(int width, int height, int areaWidth, int areaHeight) {
		if (width <= 0 || height <= 0 || areaWidth <= 0 || areaHeight <= 0) return { width, height };
		const float fit = std::min({ 1.0f, 0.9f * areaWidth / width, 0.9f * areaHeight / height });
		return { static_cast<int>(width * fit), static_cast<int>(height * fit) };
	}

}
