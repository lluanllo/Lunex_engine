#include "stpch.h"
#include "UiDriver.h"

#include "Core/Application.h"
#include "Core/Input.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"
#include "ImGui/UiTestHooks.h"
#include "Input/Gamepad.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace Lunex {

	namespace {
		// ---- Script ------------------------------------------------------------

		std::vector<std::string> Split(const std::string& line) {
			std::vector<std::string> out;
			size_t i = 0;
			while (i < line.size()) {
				while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) i++;
				if (i >= line.size() || line[i] == '#') break;
				std::string token;
				if (line[i] == '"') {
					i++;
					while (i < line.size() && line[i] != '"') token += line[i++];
					i++;
				}
				else {
					while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) token += line[i++];
				}
				out.push_back(token);
			}
			return out;
		}

		float Number(const std::vector<std::string>& args, size_t index, float fallback) {
			return index < args.size() ? static_cast<float>(std::atof(args[index].c_str())) : fallback;
		}

		std::string Lower(std::string text) {
			for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return text;
		}

		// ---- Keys --------------------------------------------------------------

		struct KeyInfo { KeyCode Code; ImGuiKey Key; };

		bool FindKey(const std::string& rawName, KeyInfo& out) {
			const std::string name = Lower(rawName);
			if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') {
				out = { static_cast<KeyCode>('A' + (name[0] - 'a')), static_cast<ImGuiKey>(ImGuiKey_A + (name[0] - 'a')) };
				return true;
			}
			if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') {
				out = { static_cast<KeyCode>(name[0]), static_cast<ImGuiKey>(ImGuiKey_0 + (name[0] - '0')) };
				return true;
			}
			if (name.size() >= 2 && name[0] == 'f' && std::isdigit(static_cast<unsigned char>(name[1]))) {
				const int n = std::atoi(name.c_str() + 1);
				if (n >= 1 && n <= 12) { out = { static_cast<KeyCode>(290 + n - 1), static_cast<ImGuiKey>(ImGuiKey_F1 + n - 1) }; return true; }
			}
			static const std::pair<const char*, KeyInfo> named[] = {
				{ "escape", { Key::Escape, ImGuiKey_Escape } }, { "esc", { Key::Escape, ImGuiKey_Escape } },
				{ "enter", { Key::Enter, ImGuiKey_Enter } }, { "tab", { Key::Tab, ImGuiKey_Tab } },
				{ "backspace", { Key::Backspace, ImGuiKey_Backspace } }, { "delete", { Key::Delete, ImGuiKey_Delete } },
				{ "space", { Key::Space, ImGuiKey_Space } }, { "left", { Key::Left, ImGuiKey_LeftArrow } },
				{ "right", { Key::Right, ImGuiKey_RightArrow } }, { "up", { Key::Up, ImGuiKey_UpArrow } },
				{ "down", { Key::Down, ImGuiKey_DownArrow } }, { "home", { Key::Home, ImGuiKey_Home } },
				{ "end", { Key::End, ImGuiKey_End } }, { "pageup", { Key::PageUp, ImGuiKey_PageUp } },
				{ "pagedown", { Key::PageDown, ImGuiKey_PageDown } },
				{ "ctrl", { Key::LeftControl, ImGuiKey_LeftCtrl } }, { "shift", { Key::LeftShift, ImGuiKey_LeftShift } },
				{ "alt", { Key::LeftAlt, ImGuiKey_LeftAlt } },
				{ "[", { Key::LeftBracket, ImGuiKey_LeftBracket } }, { "]", { Key::RightBracket, ImGuiKey_RightBracket } },
				{ "-", { Key::Minus, ImGuiKey_Minus } }, { "=", { Key::Equal, ImGuiKey_Equal } },
				{ ".", { Key::Period, ImGuiKey_Period } }, { ",", { Key::Comma, ImGuiKey_Comma } },
			};
			for (const auto& [n, info] : named) if (name == n) { out = info; return true; }
			return false;
		}

		ImGuiKey ModifierOf(ImGuiKey key) {
			switch (key) {
				case ImGuiKey_LeftCtrl: return ImGuiMod_Ctrl;
				case ImGuiKey_LeftShift: return ImGuiMod_Shift;
				case ImGuiKey_LeftAlt: return ImGuiMod_Alt;
				default: return ImGuiKey_None;
			}
		}

		void SendKey(const KeyInfo& key, bool down) {
			ImGuiIO& io = ImGui::GetIO();
			if (ImGuiKey mod = ModifierOf(key.Key); mod != ImGuiKey_None) io.AddKeyEvent(mod, down);
			io.AddKeyEvent(key.Key, down);
			Input::SimulateKey(key.Code, down);
			if (down) { KeyPressedEvent e(key.Code, 0); Application::Get().OnEvent(e); }
			else { KeyReleasedEvent e(key.Code); Application::Get().OnEvent(e); }
		}

		// ---- Mouse -------------------------------------------------------------

		void SendMouse(float x, float y) {
			ImGuiIO& io = ImGui::GetIO();
			io.AddMouseViewportEvent(ImGui::GetMainViewport()->ID);
			io.AddMousePosEvent(x, y);
			const ImVec2 origin = ImGui::GetMainViewport()->Pos;   // ImGui: screen pixels; Lunex: window pixels
			Input::SimulateMousePosition(x - origin.x, y - origin.y);
		}

		void SendButton(int button, bool down) {
			ImGui::GetIO().AddMouseButtonEvent(button, down);
			const MouseCode code = static_cast<MouseCode>(button);
			Input::SimulateMouseButton(code, down);
			if (down) { MouseButtonPressedEvent e(code); Application::Get().OnEvent(e); }
			else { MouseButtonReleasedEvent e(code); Application::Get().OnEvent(e); }
		}

		// ---- Widgets -----------------------------------------------------------

		bool LabelMatches(const std::string& label, const std::string& pattern) {
			if (!pattern.empty() && pattern[0] == '~') return label.find(pattern.substr(1)) != std::string::npos;
			if (label == pattern) return true;
			const size_t hashes = label.find("##");
			return hashes != std::string::npos && label.substr(0, hashes) == pattern;
		}

		const UiTest::Item* FindItem(const std::string& label, const std::string& window) {
			const UiTest::Item* found = nullptr;
			for (const UiTest::Item& item : UiTest::Items()) {
				if (!LabelMatches(item.Label, label)) continue;
				if (!window.empty() && item.Window.find(window) == std::string::npos) continue;
				const ImVec2 min(std::max(item.Min.x, item.ClipMin.x), std::max(item.Min.y, item.ClipMin.y));
				const ImVec2 max(std::min(item.Max.x, item.ClipMax.x), std::min(item.Max.y, item.ClipMax.y));
				if (max.x <= min.x || max.y <= min.y) continue;   // scrolled away or clipped
				found = &item;   // the last one drawn: popups and overlays come last
			}
			return found;
		}

		ImVec2 Center(const UiTest::Item& item) {
			const ImVec2 min(std::max(item.Min.x, item.ClipMin.x), std::max(item.Min.y, item.ClipMin.y));
			const ImVec2 max(std::min(item.Max.x, item.ClipMax.x), std::min(item.Max.y, item.ClipMax.y));
			return ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
		}

		bool WindowPoint(const std::string& name, float fx, float fy, ImVec2& out) {
			ImGuiContext& g = *ImGui::GetCurrentContext();
			for (int i = g.Windows.Size - 1; i >= 0; i--) {
				ImGuiWindow* window = g.Windows[i];
				if (!window->WasActive || window->Hidden) continue;
				if (std::string(window->Name).find(name) == std::string::npos) continue;
				const ImRect r = window->InnerRect;
				out = ImVec2(r.Min.x + (r.Max.x - r.Min.x) * fx, r.Min.y + (r.Max.y - r.Min.y) * fy);
				return true;
			}
			return false;
		}

		int ButtonOf(const std::string& name) {
			const std::string n = Lower(name);
			return n == "right" ? 1 : n == "middle" ? 2 : 0;
		}

	}

	// ============================================================================
	// SCRIPT
	// ============================================================================

	bool UiDriver::Load() {
		const char* script = std::getenv("LUNEX_UITEST");
		if (!script || !*script) return false;
		std::ifstream file(script);
		if (!file) { LNX_LOG_ERROR("UI test: cannot read {0}", script); return false; }

		const char* output = std::getenv("LUNEX_UITEST_OUT");
		m_Output = output && *output ? std::filesystem::path(output) : std::filesystem::path(script).parent_path();
		std::error_code ec;
		std::filesystem::create_directories(m_Output, ec);
		m_Log.open(m_Output / "uitest.log");

		std::string line;
		int number = 0;
		while (std::getline(file, line)) {
			number++;
			std::vector<std::string> tokens = Split(line);
			if (tokens.empty()) continue;
			Command command;
			command.Name = Lower(tokens[0]);
			command.Args.assign(tokens.begin() + 1, tokens.end());
			command.Line = number;
			m_Commands.push_back(std::move(command));
		}

		m_Active = true;
		m_Last = ImGui::GetTime();
		UiTest::Enable(true);
		UiTest::SetBeforeNewFrame([this] { Step(); });
		Log("UI test " + std::string(script) + ": " + std::to_string(m_Commands.size()) + " commands");
		return true;
	}

	void UiDriver::Log(const std::string& text) {
		LNX_LOG_INFO("[UiTest] {0}", text);
		if (m_Log) { m_Log << text << "\n"; m_Log.flush(); }
	}

	void UiDriver::Result(bool pass, const std::string& text) {
		(pass ? m_Passed : m_Failed)++;
		Log(std::string(pass ? "PASS " : "FAIL ") + text);
	}

	void UiDriver::Step() {
		if (!m_Active || m_Finished) return;
		const double now = ImGui::GetTime();
		const float seconds = static_cast<float>(now - m_Last);
		m_Last = now;
		if (IsReady && !IsReady()) return;

		// The cursor stays where the test left it (the platform backend queues the real one each frame)
		if (m_Phase > 0 || m_X != 0.0f || m_Y != 0.0f) SendMouse(m_X, m_Y);

		if (m_Wait > 0.0f) { m_Wait -= std::min(seconds, 0.1f); return; }
		if (m_Frames > 0) { m_Frames--; return; }

		if (m_Next >= m_Commands.size()) {
			m_Finished = true;
			Input::ClearSimulation();
			Log("DONE " + std::to_string(m_Passed) + " passed, " + std::to_string(m_Failed) + " failed");
			if (OnFinished) OnFinished();
			return;
		}
		Command& command = m_Commands[m_Next];
		if (Run(command)) { m_Next++; m_Phase = 0; }
	}

	bool UiDriver::Run(Command& c) {
		const auto& a = c.Args;
		const std::string where = "line " + std::to_string(c.Line) + " " + c.Name;
		auto arg = [&](size_t i) { return i < a.size() ? a[i] : std::string(); };
		auto windowArg = [&](size_t i) { return arg(i) == "in" ? arg(i + 1) : std::string(); };

		if (c.Name == "wait") { m_Wait = Number(a, 0, 1.0f); return true; }
		if (c.Name == "frames") { m_Frames = static_cast<int>(Number(a, 0, 1.0f)); return true; }
		if (c.Name == "log") { Log(arg(0)); return true; }
		if (c.Name == "quit") { m_Next = m_Commands.size(); return false; }
		if (c.Name == "save-project-as") { if (OnSaveProjectAs) OnSaveProjectAs(arg(0)); m_Frames = 30; return true; }
		if (c.Name == "scene") { if (OnOpenScene) OnOpenScene(arg(0)); m_Frames = 30; return true; }
		if (c.Name == "import") { if (OnImport) OnImport({ a.begin(), a.end() }); m_Frames = 2; return true; }
		if (c.Name == "play") { if (OnPlay) OnPlay(); m_Frames = 10; return true; }
		if (c.Name == "simulate") { if (OnSimulate) OnSimulate(); m_Frames = 10; return true; }
		if (c.Name == "stop") { if (OnStop) OnStop(); m_Frames = 10; return true; }
		if (c.Name == "pause") { if (OnPause) OnPause(); m_Frames = 2; return true; }
		if (c.Name == "select") {
			if (!OnSelect || !OnSelect(arg(0))) Result(false, where + ": no entity named " + arg(0));
			m_Frames = 3;
			return true;
		}
		// camera ex ey ez tx ty tz [fov]: the view of the editor
		if (c.Name == "camera") {
			const auto number = [&](size_t i) { return a.size() > i ? static_cast<float>(std::atof(a[i].c_str())) : 0.0f; };
			if (a.size() < 6) Result(false, where + ": camera needs an eye and a target");
			else if (OnCamera) OnCamera({ number(0), number(1), number(2) }, { number(3), number(4), number(5) }, number(6));
			return true;
		}
		// picture <name> [width height] [frames]: only the scene
		if (c.Name == "picture") {
			const auto number = [&](size_t i, int otherwise) { return a.size() > i ? std::atoi(a[i].c_str()) : otherwise; };
			if (!m_InPicture) { if (OnPicture) OnPicture(m_Output / (arg(0) + ".png"), { number(1, 0), number(2, 0) }, number(3, 60)); m_InPicture = true; return false; }
			if (IsTakingPicture && IsTakingPicture()) return false;
			m_InPicture = false;
			m_Frames = 30;   // (it is read back and written in the meantime)
			return true;
		}
		if (c.Name == "shot") {
			const std::filesystem::path path = m_Output / (arg(0) + ".bmp");
			UiTest::CaptureFrame(path);
			Log("shot " + path.filename().string());
			return true;
		}
		if (c.Name == "expect" || c.Name == "expect-not") {
			const bool found = FindItem(arg(0), windowArg(1)) != nullptr;
			const bool want = c.Name == "expect";
			Result(found == want, where + " \"" + arg(0) + "\"" + (found ? " is there" : " is not there"));
			return true;
		}
		if (c.Name == "type") {
			for (char ch : arg(0)) ImGui::GetIO().AddInputCharacter(static_cast<unsigned int>(static_cast<unsigned char>(ch)));
			m_Frames = 2;
			return true;
		}
		if (c.Name == "key" || c.Name == "hold" || c.Name == "release") {
			if (m_Phase == 0) {
				m_Keys.clear();
				std::stringstream chord(arg(0));
				std::string part;
				while (std::getline(chord, part, '+')) m_Keys.push_back(part);
				for (const std::string& name : m_Keys) {
					KeyInfo key;
					if (!FindKey(name, key)) { Result(false, where + ": unknown key " + name); return true; }
				}
			}
			KeyInfo key;
			if (c.Name == "hold" || c.Name == "release") {
				for (const std::string& name : m_Keys) if (FindKey(name, key)) SendKey(key, c.Name == "hold");
				m_Frames = 2;
				return true;
			}
			if (m_Phase == 0) {   // modifiers first, then the key; released the next frame in reverse
				for (const std::string& name : m_Keys) if (FindKey(name, key)) SendKey(key, true);
				m_Phase = 1;
				return false;
			}
			for (auto it = m_Keys.rbegin(); it != m_Keys.rend(); ++it) if (FindKey(*it, key)) SendKey(key, false);
			m_Frames = 3;
			return true;
		}

		if (c.Name == "pad") {
			const auto& names = Gamepad::ButtonNames();
			const auto it = std::find(names.begin(), names.end(), arg(0));
			if (it == names.end()) { Result(false, where + ": unknown button " + arg(0)); return true; }
			Gamepad::Simulate(static_cast<GamepadButton>(it - names.begin()), m_Phase == 0);
			m_Frames = 3;
			return m_Phase++ != 0;
		}

		// ---- Mouse on a widget or on a point of a window ----
		const bool onItem = c.Name == "click" || c.Name == "rclick" || c.Name == "dclick" || c.Name == "hover";
		const bool onPixel = c.Name == "click-px" || c.Name == "rclick-px" || c.Name == "hover-px" || c.Name == "dclick-px";
		const bool onPoint = onPixel || c.Name == "click-at" || c.Name == "rclick-at" || c.Name == "hover-at" || c.Name == "dclick-at";
		if (onItem || onPoint) {
			if (m_Phase == 0) {
				ImVec2 target;
				if (onItem) {
					const UiTest::Item* item = FindItem(arg(0), windowArg(1));
					if (!item) { Result(false, where + ": no visible widget \"" + arg(0) + "\""); return true; }
					target = Center(*item);
				}
				else if (onPixel) {   // pixels of the editor window
					const ImVec2 origin = ImGui::GetMainViewport()->Pos;
					target = ImVec2(origin.x + Number(a, 0, 0.0f), origin.y + Number(a, 1, 0.0f));
				}
				else if (!WindowPoint(arg(0), Number(a, 1, 0.5f), Number(a, 2, 0.5f), target)) {
					Result(false, where + ": no window \"" + arg(0) + "\"");
					return true;
				}
				m_X = target.x;
				m_Y = target.y;
				SendMouse(m_X, m_Y);
				m_Phase = 1;
				m_Frames = 2;   // hovered before it is pressed
				return false;
			}
			const bool hover = c.Name.rfind("hover", 0) == 0;
			const bool twice = c.Name.rfind("dclick", 0) == 0;
			const int button = c.Name[0] == 'r' ? 1 : 0;
			if (hover) { m_Frames = 3; return true; }
			const int presses = twice ? 2 : 1;
			if (m_Phase <= presses * 2) {
				SendButton(button, (m_Phase % 2) == 1);
				m_Phase++;
				return false;
			}
			m_Frames = 4;
			return true;
		}

		// Mouse wheel over a pixel of the editor window: scroll-px <x> <y> <notches> (negative: down)
		if (c.Name == "scroll-px") {
			if (m_Phase == 0) {
				const ImVec2 origin = ImGui::GetMainViewport()->Pos;
				m_X = origin.x + Number(a, 0, 0.0f);
				m_Y = origin.y + Number(a, 1, 0.0f);
				SendMouse(m_X, m_Y);
				m_Phase = 1;
				m_Frames = 2;
				return false;
			}
			ImGui::GetIO().AddMouseWheelEvent(0.0f, Number(a, 2, -1.0f));
			Input::AddMouseWheel(0.0f, Number(a, 2, -1.0f));
			m_Frames = 3;
			return true;
		}

		// A drag in parts, to look at what happens while the button is down
		if (c.Name == "take-px" || c.Name == "carry-px") {
			const bool take = c.Name == "take-px";
			const int steps = std::max(1, static_cast<int>(Number(a, take ? 4 : 2, 12.0f)));
			const ImVec2 origin = ImGui::GetMainViewport()->Pos;
			if (m_Phase == 0) {
				if (take) { m_X = origin.x + Number(a, 0, 0.0f); m_Y = origin.y + Number(a, 1, 0.0f); }
				m_X0 = m_X; m_Y0 = m_Y;
				m_X1 = origin.x + Number(a, take ? 2 : 0, 0.0f);
				m_Y1 = origin.y + Number(a, take ? 3 : 1, 0.0f);
				SendMouse(m_X, m_Y);
				m_Phase = 1;
				m_Frames = 2;
				return false;
			}
			if (m_Phase == 1) { if (take) SendButton(0, true); m_Phase = 2; m_Frames = 1; return false; }
			const float t = static_cast<float>(m_Phase - 1) / static_cast<float>(steps);
			m_X = m_X0 + (m_X1 - m_X0) * t;
			m_Y = m_Y0 + (m_Y1 - m_Y0) * t;
			SendMouse(m_X, m_Y);
			return ++m_Phase >= steps + 2;
		}
		if (c.Name == "let-go") { SendButton(0, false); m_Frames = 2; return true; }

		if (c.Name == "drag-at" || c.Name == "drag-px") {
			const bool pixels = c.Name == "drag-px";
			const size_t first = pixels ? 0 : 1;   // drag-px has no window name
			const int button = ButtonOf(arg(first + 4));
			const int steps = std::max(1, static_cast<int>(Number(a, first + 5, 12.0f)));
			if (m_Phase == 0) {
				ImVec2 from, to;
				const ImVec2 origin = ImGui::GetMainViewport()->Pos;
				if (pixels) {
					from = ImVec2(origin.x + Number(a, 0, 0.0f), origin.y + Number(a, 1, 0.0f));
					to = ImVec2(origin.x + Number(a, 2, 0.0f), origin.y + Number(a, 3, 0.0f));
				}
				else if (!WindowPoint(arg(0), Number(a, 1, 0.5f), Number(a, 2, 0.5f), from) ||
					!WindowPoint(arg(0), Number(a, 3, 0.5f), Number(a, 4, 0.5f), to)) {
					Result(false, where + ": no window \"" + arg(0) + "\"");
					return true;
				}
				m_X = m_X0 = from.x; m_Y = m_Y0 = from.y; m_X1 = to.x; m_Y1 = to.y;
				SendMouse(m_X, m_Y);
				m_Phase = 1;
				m_Frames = 2;
				return false;
			}
			if (m_Phase == 1) { SendButton(button, true); m_Phase = 2; return false; }
			if (m_Phase < steps + 2) {
				const float t = static_cast<float>(m_Phase - 1) / steps;
				m_X = m_X0 + (m_X1 - m_X0) * t;
				m_Y = m_Y0 + (m_Y1 - m_Y0) * t;
				SendMouse(m_X, m_Y);
				m_Phase++;
				return false;
			}
			m_X = m_X1; m_Y = m_Y1;
			SendMouse(m_X, m_Y);
			SendButton(button, false);
			m_Frames = 4;
			return true;
		}

		Result(false, where + ": unknown command");
		return true;
	}

}
