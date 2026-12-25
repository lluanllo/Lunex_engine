#include "stpch.h"
#include "DevTools.h"
#include "Network/NetSession.h"
#include "Plugins/PluginManager.h"

#include "GameSession.h"

#include "Core/KeyCodes.h"
#include "Log/Log.h"
#include "Project/Export/BuildProfile.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"
#include "Scene/Scene.h"
#include "Scripting/Runtime/GameSettings.h"
#include "Scripting/ScriptingEngine.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace Lunex {

	namespace {
		constexpr size_t kMaxLines = 400;

		std::string Trim(const std::string& s) {
			const auto first = s.find_first_not_of(" \t\r\n");
			if (first == std::string::npos) return {};
			return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
		}

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		std::string ValueText(const SettingValue& v) {
			if (v.Count == 0) return v.Text;
			std::string text;
			for (int i = 0; i < v.Count; ++i) {
				char number[32];
				std::snprintf(number, sizeof(number), "%g", v.Numbers[i]);
				if (i) text += " ";
				text += number;
			}
			return text;
		}

		ImVec4 LevelColor(int level) {
			switch (level) {
				case 0: case 1: return ImVec4(0.6f, 0.6f, 0.6f, 1.0f);
				case 3: return ImVec4(0.95f, 0.75f, 0.3f, 1.0f);
				case 4: case 5: return ImVec4(0.95f, 0.4f, 0.35f, 1.0f);
				case 6: return ImVec4(0.55f, 0.8f, 1.0f, 1.0f);   // what was typed
				default: return ImVec4(0.9f, 0.9f, 0.9f, 1.0f);
			}
		}
	}

	void DevTools::Init(const Context& context, bool console, bool stats) {
		m_Context = context;
		m_Active = true;
		m_Console = console;
		m_Stats = stats;
		m_FocusInput = console;
		Log::SetLogCallback([this](LogCallbackLevel level, const std::string& message, const std::string&) {
			std::scoped_lock lock(m_Lock);
			m_Lines.push_back({ message, static_cast<int>(level) });
			while (m_Lines.size() > kMaxLines) m_Lines.pop_front();
			m_ScrollToEnd = true;
		});
	}

	void DevTools::Shutdown() {
		if (m_Active) Log::ClearLogCallback();
		m_Active = false;
	}

	bool DevTools::OnKey(KeyCode key) {
		if (!m_Active) return false;
		if (key == Key::F1 || key == Key::GraveAccent) {
			m_Console = !m_Console;
			m_FocusInput = m_Console;
			// The key that closed it may have typed itself into the line
			if (char* tick = std::strchr(m_Input, '`')) *tick = '\0';
			return true;
		}
		if (key == Key::F3) { m_Stats = !m_Stats; return true; }
		return false;
	}

	void DevTools::Print(const std::string& text, int level) {
		std::scoped_lock lock(m_Lock);
		m_Lines.push_back({ text, level });
		while (m_Lines.size() > kMaxLines) m_Lines.pop_front();
		m_ScrollToEnd = true;
	}

	void DevTools::Execute(const std::string& commands) {
		std::string line;
		std::stringstream stream(commands);
		while (std::getline(stream, line, ';')) {
			line = Trim(line);
			if (!line.empty()) Run(line);
		}
	}

	void DevTools::Run(const std::string& line) {
		Print("> " + line, 6);
		std::stringstream stream(line);
		std::string command;
		stream >> command;
		command = Lower(command);
		std::string rest;
		std::getline(stream, rest);
		rest = Trim(rest);
		auto say = [this](const std::string& text) { Print(text); LNX_LOG_INFO("Console: {0}", text); };
		auto fail = [this](const std::string& text) { Print(text, 4); LNX_LOG_WARN("Console: {0}", text); };

		if (command == "help") {
			for (const char* help : {
				"get <setting>            a project setting: get PostProcessPreferences.Exposure",
				"set <setting> <value>    set PostProcessPreferences.EnableSSGI false",
				"scene <scene>            load a scene of the game (relative to the assets)",
				"timescale <x>            game speed (1 normal, 0 stopped)",
				"pause / resume           the game stops / goes on",
				"debugdraw [on|off]       what scripts and blueprints draw to debug",
				"stats                    frame rate and build (F3)",
				"clear / quit" })
				Print(help);
			for (const Plugins::Command& c : Plugins::GetCommands()) Print(c.Name + "    " + c.Help + " (" + c.Plugin + ")");
		}
		else if (command == "get") {
			SettingValue value;
			if (rest.empty()) fail("get <setting>");
			else if (!GameSettings::Get(rest, value)) fail("No setting " + rest);
			else say(rest + " = " + ValueText(value));
		}
		else if (command == "set") {
			const auto space = rest.find_first_of(" \t=");
			const std::string path = Trim(rest.substr(0, space));
			std::string value = space == std::string::npos ? std::string() : Trim(rest.substr(space));
			if (!value.empty() && value.front() == '=') value = Trim(value.substr(1));
			std::vector<std::string> failed;
			if (path.empty() || value.empty()) fail("set <setting> <value>");
			else if (BuildProfiles::ApplyOverrides({ { path, value } }, &failed) == 0) fail("Could not set " + path + " to " + value);
			else {
				SettingValue now;
				GameSettings::Get(path, now);
				say(path + " = " + ValueText(now));
			}
		}
		else if (command == "scene") {
			if (rest.empty()) fail("scene <scene>");
			else { ScriptingEngine::RequestSceneLoad(rest); say("Loading " + rest); }
		}
		else if (command == "timescale") {
			if (rest.empty()) say("timescale = " + std::to_string(Scene::GetTimeScale()));
			else { Scene::SetTimeScale(std::strtof(rest.c_str(), nullptr)); say("timescale = " + std::to_string(Scene::GetTimeScale())); }
		}
		else if (command == "pause" || command == "resume") {
			if (m_Context.Session && m_Context.Session->Active()) {
				m_Context.Session->Active()->SetPaused(command == "pause");
				say(command == "pause" ? "Paused" : "Resumed");
			}
		}
		else if (command == "debugdraw") {
			if (m_Context.DebugDraw) {
				const std::string arg = Lower(rest);
				*m_Context.DebugDraw = arg.empty() ? !*m_Context.DebugDraw : (arg == "on" || arg == "1" || arg == "true");
				say(std::string("debugdraw ") + (*m_Context.DebugDraw ? "on" : "off"));
			}
		}
		else if (command == "stats") { m_Stats = !m_Stats; }
		else if (command == "clear") { std::scoped_lock lock(m_Lock); m_Lines.clear(); }
		else if (command == "quit" || command == "exit") { if (m_Context.Quit) m_Context.Quit(); }
		else {
			// A plugin's command (Plugins/PluginManager.h)
			std::string answer;
			if (Plugins::RunCommand(line, answer)) say(answer);
			else fail("Unknown command '" + command + "' (help)");
		}
	}

	void DevTools::Draw() {
		if (!m_Active) return;
		const float dt = ImGui::GetIO().DeltaTime;
		if (dt > 0.0f) m_FrameMs = m_FrameMs <= 0.0f ? dt * 1000.0f : m_FrameMs + (dt * 1000.0f - m_FrameMs) * 0.05f;
		if (m_Stats) DrawStats();
		if (m_Console) DrawConsole();
	}

	void DevTools::DrawStats() {
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x - 12.0f, viewport->Pos.y + (m_Console ? viewport->Size.y * 0.42f : 0.0f) + 12.0f),
			ImGuiCond_Always, ImVec2(1.0f, 0.0f));
		ImGui::SetNextWindowBgAlpha(0.6f);
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking;
		if (ImGui::Begin("##DevStats", nullptr, flags)) {
			const float fps = m_FrameMs > 0.0f ? 1000.0f / m_FrameMs : 0.0f;
			ImGui::TextColored(fps >= 55.0f ? ImVec4(0.45f, 0.9f, 0.45f, 1.0f) : fps >= 28.0f ? ImVec4(0.95f, 0.8f, 0.3f, 1.0f) : ImVec4(0.95f, 0.4f, 0.35f, 1.0f),
				"%.0f FPS  %.2f ms", fps, m_FrameMs);
			const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
			ImGui::Text("%.0f x %.0f  %s  %s", viewport->Size.x, viewport->Size.y, vulkan ? "Vulkan" : "OpenGL",
				RenderEngineToString(RenderPipelineRegistry::GetRequested()));
			if (vulkan) {
				const auto& stats = VulkanSceneRenderer::Get().GetStats();
				ImGui::Text("%u draws, %u objects  %u triangles  %u lights", stats.DrawCalls, stats.Instances, stats.Triangles, stats.Lights);
				if (stats.GpuMs >= 0.0f) ImGui::Text("CPU %.2f ms  GPU %.2f ms", stats.CpuMs, stats.GpuMs);
			}
			else {
				const auto stats = DeferredRenderer::GetStats();
				ImGui::Text("%u draws", stats.GeometryDrawCalls + stats.LightingDrawCalls);
			}
			const BuildProfile& profile = GameBuild::Profile();
			ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "%s  %s  %s", profile.Name.c_str(), GameBuild::ConfigurationName().c_str(), profile.Platform.c_str());
			if (Scene::GetTimeScale() != 1.0f) ImGui::TextColored(ImVec4(0.95f, 0.8f, 0.3f, 1.0f), "timescale %.2f", Scene::GetTimeScale());
			if (NetSession::GetRole() != NetSession::Role::Offline) {
				const NetSession::Stats net = NetSession::GetStats();
				ImGui::Text("%s  player %u  %zu players  %u objects", NetSession::IsServer() ? "server" : NetSession::IsConnected() ? "client" : "joining",
					NetSession::LocalPlayer(), NetSession::GetPlayers().size(), net.Objects);
				ImGui::Text("ping %.0f ms  up %.1f KB/s  down %.1f KB/s", net.PingMs, net.SentKBs, net.ReceivedKBs);
			}
		}
		ImGui::End();
	}

	void DevTools::DrawConsole() {
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->Pos, ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, viewport->Size.y * 0.42f), ImGuiCond_Always);
		ImGui::SetNextWindowBgAlpha(0.85f);
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDocking;
		if (ImGui::Begin("##DevConsole", nullptr, flags)) {
			const float inputHeight = ImGui::GetFrameHeightWithSpacing();
			ImGui::BeginChild("##lines", ImVec2(0.0f, -inputHeight), false, ImGuiWindowFlags_HorizontalScrollbar);
			{
				std::scoped_lock lock(m_Lock);
				for (const Line& line : m_Lines) {
					ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(line.Level));
					ImGui::TextUnformatted(line.Text.c_str());
					ImGui::PopStyleColor();
				}
				if (m_ScrollToEnd) { ImGui::SetScrollHereY(1.0f); m_ScrollToEnd = false; }
			}
			ImGui::EndChild();

			ImGui::SetNextItemWidth(-1.0f);
			if (m_FocusInput) { ImGui::SetKeyboardFocusHere(); m_FocusInput = false; }
			auto history = [](ImGuiInputTextCallbackData* data) -> int {
				DevTools& self = *static_cast<DevTools*>(data->UserData);
				if (self.m_History.empty()) return 0;
				const int count = static_cast<int>(self.m_History.size());
				if (data->EventKey == ImGuiKey_UpArrow) self.m_HistoryAt = self.m_HistoryAt < 0 ? count - 1 : std::max(0, self.m_HistoryAt - 1);
				else if (data->EventKey == ImGuiKey_DownArrow) self.m_HistoryAt = self.m_HistoryAt < 0 ? -1 : (self.m_HistoryAt + 1 < count ? self.m_HistoryAt + 1 : -1);
				data->DeleteChars(0, data->BufTextLen);
				if (self.m_HistoryAt >= 0) data->InsertChars(0, self.m_History[self.m_HistoryAt].c_str());
				return 0;
			};
			if (ImGui::InputTextWithHint("##command", "command (help)", m_Input, sizeof(m_Input),
				ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory, history, this)) {
				const std::string line = Trim(m_Input);
				m_Input[0] = '\0';
				m_HistoryAt = -1;
				if (!line.empty()) {
					if (m_History.empty() || m_History.back() != line) m_History.push_back(line);
					Execute(line);
				}
				m_FocusInput = true;
			}
		}
		ImGui::End();
	}

}
