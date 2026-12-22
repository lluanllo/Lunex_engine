// Game options: the window values a game sets ("Window.*") and the file of the player's saved options
#include "../Suite.h"
#include "stpch.h"
#include "Scripting/Runtime/GameOptionsFile.h"
#include "Scripting/Runtime/GameWindow.h"

#include <cstdio>
#include <limits>

namespace Suite_GameOptions {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	SettingValue Number(float n) { SettingValue v; v.Count = 1; v.Numbers[0] = n; return v; }
	SettingValue Text(const char* t) { SettingValue v; v.Text = t; return v; }
	float Get(const char* path) { SettingValue v; return GameWindow::Get(path, v) && v.Count == 1 ? v.Numbers[0] : -1.0f; }

	void Window() {
		GameWindow::Screen screen{ 1920, 1080, { { 1280, 720 }, { 1920, 1080 } } };
		GameWindow::Begin({}, screen, true);
		GameWindow::Change change;
		SettingValue v;
		Check(!GameWindow::TakeChange(change), "nothing changed at the start");
		Check(GameWindow::Get("Window.Resolutions", v) && v.Text == "1280x720 1920x1080", "resolutions as text");
		Check(Get("Window.DesktopWidth") == 1920 && Get("Window.Available") == 1, "the screen");

		Check(GameWindow::Set("Window.VSync", Number(1)) && GameWindow::TakeChange(change) && change.Now.VSync && !change.Geometry, "VSync leaves the size alone");
		Check(GameWindow::Set("Window.Width", Number(1600)) && GameWindow::Set("Window.Height", Number(900)), "a size");
		Check(GameWindow::TakeChange(change) && change.Geometry && change.Now.Width == 1600 && change.Now.Height == 900 && change.Now.SizeChosen, "width and height come together");
		Check(!GameWindow::TakeChange(change), "a change is taken once");

		Check(GameWindow::Set("Window.Mode", Text("fullscreen")) && GameWindow::Get("Window.Mode", v) && v.Text == "Fullscreen", "mode by name");
		Check(GameWindow::Set("Window.Mode", Number(0)) && !GameWindow::Current().Fullscreen, "mode by number");
		Check(!GameWindow::Set("Window.Mode", Text("sideways")), "an unknown mode");
		Check(!GameWindow::Set("Window.Width", Number(10)) && !GameWindow::Set("Window.Width", Number(1e9f)) && Get("Window.Width") == 1600, "sizes no window can have");
		Check(!GameWindow::Set("Window.Height", Number(std::numeric_limits<float>::quiet_NaN())) && !GameWindow::Set("Window.Height", Text("tall")), "a height that is no number");
		Check(!GameWindow::Set("Window.Available", Number(0)) && !GameWindow::Set("Window.Nothing", Number(0)), "read only and unknown paths");

		GameWindow::Set("Window.FrameRateLimit", Number(3));
		Check(Get("Window.FrameRateLimit") == 10, "a limit too low to use the menu");
		GameWindow::Set("Window.FrameRateLimit", Number(-5));
		Check(Get("Window.FrameRateLimit") == 0, "no limit");

		Check(GameWindow::FitSize(1280, 720, 1920, 1032) == std::pair(1280, 720), "a size that fits");
		const auto [w, h] = GameWindow::FitSize(3840, 2160, 1920, 1032);
		Check(w <= 1728 && h <= 929 && std::abs(w / float(h) - 16.0f / 9.0f) < 0.01f, "a size that does not fit keeps its shape");
		Check(GameWindow::FitSize(800, 600, 0, 0) == std::pair(800, 600), "no screen");
	}

	void File() {
		GameOptionsFile::Options options, back;
		options["Window.Mode"] = Text("Fullscreen");
		options["User.Sensitivity"] = Number(0.123456789f);
		options["User.Name"] = Text("a: \"b\" #\n\xC3\xB1 [1]");
		options["User.Digits"] = Text("42");
		SettingValue color;
		color.Count = 3;
		color.Numbers[0] = 0.5f; color.Numbers[1] = -1.0f; color.Numbers[2] = 1e-7f;
		options["User.Color"] = color;
		std::string error;
		Check(GameOptionsFile::Read(GameOptionsFile::Write(options), back, error) && back.size() == options.size(), "round trip");
		for (const auto& [path, value] : options)
			Check(back[path].Count == value.Count && back[path].Text == value.Text && std::equal(value.Numbers, value.Numbers + 4, back[path].Numbers), path.c_str());

		Check(GameOptionsFile::Read(GameOptionsFile::Write({}), back, error) && back.empty(), "no options");
		for (const char* damaged : { "", "Options", "Options: [1, 2]", "Version: 1", "{{{", "Options: {A: [1, 2", "\x01\x02\xFF" })
			Check(!GameOptionsFile::Read(damaged, back, error) && back.empty() && !error.empty(), "a damaged file");
		Check(GameOptionsFile::Read("Version: 9\nOptions: {A: [1], B: [x], C: [1, 2, 3, 4, 5], D: {E: 1}, F: [.nan], G: [], H: [2]}", back, error)
			&& back.size() == 2 && back["A"].Numbers[0] == 1 && back["H"].Numbers[0] == 2, "one bad option does not lose the others");
	}

	int RunSuite() {
		Window();
		File();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("GameOptions", &Suite_GameOptions::RunSuite);
