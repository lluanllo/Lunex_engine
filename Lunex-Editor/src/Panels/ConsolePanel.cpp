#include "ConsolePanel.h"
#include "Editor/Layout/EditorLayouts.h"
#include "ImGui/ImGuiLayer.h"
#include "Project/Project.h"
#include "Log/Log.h"
#include "Plugins/PluginManager.h"
#include "Utils/PlatformUtils.h"

#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Icons/Icons.h"

#include <imgui.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <chrono>

namespace Lunex {

	ConsolePanel* ConsolePanel::s_Instance = nullptr;

	// ========== ConsoleTab Implementation ==========

	ConsoleTab::ConsoleTab(const std::string& name)
		: m_Name(name) {
	}

	void ConsoleTab::AddLog(const std::string& message, LogLevel level, const std::string& category) {
		m_LogOutput.AddMessage(message, level, category);
	}

	void ConsoleTab::Clear() {
		m_LogOutput.Clear();
	}

	void ConsoleTab::Draw() {
		m_LogOutput.RenderMessages();
	}

	// ========================================
	// TERMINAL TAB IMPLEMENTATION
	// ========================================

	TerminalTab::TerminalTab(const std::string& name, const std::filesystem::path& workingDirectory, TerminalType type)
		: ConsoleTab(name), m_WorkingDirectory(workingDirectory), m_TerminalType(type) {

		// Start the terminal process
		if (!StartProcess()) {
			AppendOutput("[ERROR] Failed to start terminal process\n");
		}
	}

	TerminalTab::~TerminalTab() {
		Terminate();
	}

	bool TerminalTab::StartProcess() {
#ifdef _WIN32
		SECURITY_ATTRIBUTES saAttr;
		saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
		saAttr.bInheritHandle = TRUE;
		saAttr.lpSecurityDescriptor = NULL;

		// Create pipes for stdin
		if (!CreatePipe(&m_StdInRead, &m_StdInWrite, &saAttr, 0)) {
			return false;
		}
		SetHandleInformation(m_StdInWrite, HANDLE_FLAG_INHERIT, 0);

		// Create pipes for stdout
		if (!CreatePipe(&m_StdOutRead, &m_StdOutWrite, &saAttr, 0)) {
			CloseHandle(m_StdInRead);
			CloseHandle(m_StdInWrite);
			return false;
		}
		SetHandleInformation(m_StdOutRead, HANDLE_FLAG_INHERIT, 0);

		// Setup startup info
		STARTUPINFOW si;
		ZeroMemory(&si, sizeof(si));
		si.cb = sizeof(si);
		si.hStdError = m_StdOutWrite;
		si.hStdOutput = m_StdOutWrite;
		si.hStdInput = m_StdInRead;
		si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
		si.wShowWindow = SW_HIDE;

		PROCESS_INFORMATION pi;
		ZeroMemory(&pi, sizeof(pi));

		// Build command line
		std::wstring cmdLine;
		if (m_TerminalType == TerminalType::PowerShell) {
			cmdLine = L"powershell.exe -NoLogo -NoExit -Command \"$Host.UI.RawUI.WindowTitle = 'Lunex Terminal'\"";
		}
		else {
			cmdLine = L"cmd.exe /K \"title Lunex Terminal\"";
		}

		// Convert working directory to wide string
		std::wstring workingDirW = m_WorkingDirectory.wstring();

		// Create process
		if (!CreateProcessW(
			NULL,
			cmdLine.data(),
			NULL,
			NULL,
			TRUE,
			CREATE_NO_WINDOW,
			NULL,
			workingDirW.empty() ? NULL : workingDirW.c_str(),
			&si,
			&pi
		)) {
			CloseHandle(m_StdInRead);
			CloseHandle(m_StdInWrite);
			CloseHandle(m_StdOutRead);
			CloseHandle(m_StdOutWrite);
			return false;
		}

		m_ProcessHandle = pi.hProcess;
		m_ThreadHandle = pi.hThread;
		m_IsRunning = true;
		m_ShouldStop = false;

		// Start reader thread
		m_ReaderThread = std::thread(&TerminalTab::ReadOutputThread, this);

		// Show startup message
		std::string typeStr = (m_TerminalType == TerminalType::PowerShell) ? "PowerShell" : "CMD";
		AppendOutput("[Lunex Terminal] Started " + typeStr + " in: " + m_WorkingDirectory.string() + "\n");
		AppendOutput("[Lunex Terminal] Type 'exit' to close the terminal\n\n");

		return true;
#else
		AppendOutput("[ERROR] Terminal not supported on this platform\n");
		return false;
#endif
	}

	void TerminalTab::StopProcess() {
#ifdef _WIN32
		m_ShouldStop = true;
		m_IsRunning = false;

		// Close write handle to signal EOF to the process
		if (m_StdInWrite) {
			CloseHandle(m_StdInWrite);
			m_StdInWrite = NULL;
		}

		// Wait for reader thread to finish
		if (m_ReaderThread.joinable()) {
			m_ReaderThread.join();
		}

		// Terminate process if still running
		if (m_ProcessHandle) {
			TerminateProcess(m_ProcessHandle, 0);
			WaitForSingleObject(m_ProcessHandle, 1000);
			CloseHandle(m_ProcessHandle);
			m_ProcessHandle = NULL;
		}

		if (m_ThreadHandle) {
			CloseHandle(m_ThreadHandle);
			m_ThreadHandle = NULL;
		}

		if (m_StdInRead) {
			CloseHandle(m_StdInRead);
			m_StdInRead = NULL;
		}

		if (m_StdOutRead) {
			CloseHandle(m_StdOutRead);
			m_StdOutRead = NULL;
		}

		if (m_StdOutWrite) {
			CloseHandle(m_StdOutWrite);
			m_StdOutWrite = NULL;
		}
#endif
	}

	void TerminalTab::ReadOutputThread() {
#ifdef _WIN32
		char buffer[4096];
		DWORD bytesRead;

		while (!m_ShouldStop && m_IsRunning) {
			// Check if there's data available
			DWORD bytesAvailable = 0;
			if (!PeekNamedPipe(m_StdOutRead, NULL, 0, NULL, &bytesAvailable, NULL)) {
				break;
			}

			if (bytesAvailable > 0) {
				if (ReadFile(m_StdOutRead, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
					buffer[bytesRead] = '\0';
					AppendOutput(std::string(buffer, bytesRead));
				}
			}
			else {
				// Small sleep to avoid busy-waiting
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}

			// Check if process is still running
			DWORD exitCode;
			if (GetExitCodeProcess(m_ProcessHandle, &exitCode) && exitCode != STILL_ACTIVE) {
				m_IsRunning = false;
				AppendOutput("\n[Lunex Terminal] Process exited with code " + std::to_string(exitCode) + "\n");
				break;
			}
		}
#endif
	}

	void TerminalTab::AppendOutput(const std::string& text) {
		std::lock_guard<std::mutex> lock(m_OutputMutex);

		// Split text by newlines and append to output lines
		std::string remaining = text;
		size_t pos;

		while ((pos = remaining.find('\n')) != std::string::npos) {
			std::string line = remaining.substr(0, pos);

			// Remove carriage return if present
			if (!line.empty() && line.back() == '\r') {
				line.pop_back();
			}

			if (!m_OutputLines.empty() && !m_OutputLines.back().empty() && m_OutputLines.back().back() != '\n') {
				// Append to last line if it doesn't end with newline
				m_OutputLines.back() += line;
				m_OutputLines.push_back("");
			}
			else {
				m_OutputLines.push_back(line);
			}

			remaining = remaining.substr(pos + 1);
		}

		// Handle remaining text (no newline at end)
		if (!remaining.empty()) {
			// Remove carriage return if present
			if (remaining.back() == '\r') {
				remaining.pop_back();
			}

			if (!m_OutputLines.empty()) {
				m_OutputLines.back() += remaining;
			}
			else {
				m_OutputLines.push_back(remaining);
			}
		}

		// Limit output buffer size
		const size_t maxLines = 10000;
		if (m_OutputLines.size() > maxLines) {
			m_OutputLines.erase(m_OutputLines.begin(), m_OutputLines.begin() + (m_OutputLines.size() - maxLines));
		}

		m_ScrollToBottom = true;
	}

	void TerminalTab::SendCommand(const std::string& command) {
#ifdef _WIN32
		if (!m_IsRunning || !m_StdInWrite) {
			AppendOutput("[ERROR] Terminal not running\n");
			return;
		}

		std::string cmdWithNewline = command + "\r\n";
		DWORD bytesWritten;

		if (!WriteFile(m_StdInWrite, cmdWithNewline.c_str(), (DWORD)cmdWithNewline.size(), &bytesWritten, NULL)) {
			AppendOutput("[ERROR] Failed to send command\n");
		}
		FlushFileBuffers(m_StdInWrite);
#endif
	}

	void TerminalTab::Terminate() {
		StopProcess();
	}

	void TerminalTab::Clear() {
		std::lock_guard<std::mutex> lock(m_OutputMutex);
		m_OutputLines.clear();
	}

	void TerminalTab::Draw() {
		using namespace UI;

		// ===== TERMINAL HEADER =====
		{
			ScopedStyle headerPadding(ImGuiStyleVar_FramePadding, ImVec2(4, 2));
			ScopedColor headerBg(ImGuiCol_ChildBg, Color(0.111f, 0.111f, 0.111f, 1.0f));

			if (BeginChild("##terminal_header", Size(0, 30), true, ImGuiWindowFlags_NoScrollbar)) {
				// Terminal type indicator
				const char* typeIcon = (m_TerminalType == TerminalType::PowerShell) ? "PS>" : "CMD>";
				TextColored(Color(0.2f, 0.6f, 1.0f, 1.0f), "%s", typeIcon);

				SameLine();

				// Working directory
				TextColored(Color(0.7f, 0.7f, 0.7f, 1.0f), "%s", m_WorkingDirectory.string().c_str());

				SameLine(ImGui::GetWindowWidth() - 150);

				// Status indicator
				if (m_IsRunning) {
					TextColored(Color(0.3f, 0.9f, 0.3f, 1.0f), "Running");
				}
				else {
					TextColored(Color(0.9f, 0.3f, 0.3f, 1.0f), "Stopped");
				}

				SameLine();

				if (Button("Clear")) {
					Clear();
				}
			}
			EndChild();
		}

		// ===== TERMINAL OUTPUT =====
		DrawTerminalOutput();

		// ===== TERMINAL INPUT =====
		DrawTerminalInput();
	}

	void TerminalTab::DrawTerminalOutput() {
		using namespace UI;
		
		ScopedColor outputBg(ImGuiCol_ChildBg, Color(0.061f, 0.061f, 0.061f, 1.0f));
		ScopedStyle outputSpacing(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));

		float inputHeight = 30.0f;
		ScopedFont mono(ImGuiLayer::Fonts().Mono);
		if (BeginChild("##terminal_output", Size(0, -inputHeight), false, ImGuiWindowFlags_HorizontalScrollbar)) {
			ScopedColor textColor(ImGuiCol_Text, Color(0.9f, 0.9f, 0.9f, 1.0f));

			{
				std::lock_guard<std::mutex> lock(m_OutputMutex);
				for (const auto& line : m_OutputLines) {
					ImGui::TextUnformatted(line.c_str());
				}
			}

			// Auto-scroll
			if (m_ScrollToBottom) {
				ImGui::SetScrollHereY(1.0f);
				m_ScrollToBottom = false;
			}
		}
		EndChild();
	}

	void TerminalTab::DrawTerminalInput() {
		using namespace UI;
		
		ScopedColor inputColors({
			{ImGuiCol_FrameBg, Color(0.091f, 0.091f, 0.091f, 1.0f)},
			{ImGuiCol_FrameBgHovered, Color(0.131f, 0.131f, 0.131f, 1.0f)},
			{ImGuiCol_FrameBgActive, Color(0.164f, 0.164f, 0.164f, 1.0f)}
		});

		ImGui::PushItemWidth(-1);

		// Input prompt
		const char* prompt = (m_TerminalType == TerminalType::PowerShell) ? "PS> " : "> ";

		ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue |
			ImGuiInputTextFlags_CallbackHistory |
			ImGuiInputTextFlags_CallbackCompletion;

		// History callback
		auto historyCallback = [](ImGuiInputTextCallbackData* data) -> int {
			TerminalTab* terminal = (TerminalTab*)data->UserData;

			if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
				int prevHistoryPos = terminal->m_HistoryPos;

				if (data->EventKey == ImGuiKey_UpArrow) {
					if (terminal->m_HistoryPos == -1)
						terminal->m_HistoryPos = (int)terminal->m_CommandHistory.size() - 1;
					else if (terminal->m_HistoryPos > 0)
						terminal->m_HistoryPos--;
				}
				else if (data->EventKey == ImGuiKey_DownArrow) {
					if (terminal->m_HistoryPos != -1) {
						terminal->m_HistoryPos++;
						if (terminal->m_HistoryPos >= (int)terminal->m_CommandHistory.size())
							terminal->m_HistoryPos = -1;
					}
				}

				if (prevHistoryPos != terminal->m_HistoryPos) {
					const char* historyStr = (terminal->m_HistoryPos >= 0) ?
						terminal->m_CommandHistory[terminal->m_HistoryPos].c_str() : "";
					data->DeleteChars(0, data->BufTextLen);
					data->InsertChars(0, historyStr);
				}
			}

			return 0;
			};

		TextColored(Color(0.2f, 0.8f, 0.2f, 1.0f), "%s", prompt);
		SameLine();

		{
			ScopedColor cmdTextColor(ImGuiCol_Text, Color(0.9f, 0.9f, 0.9f, 1.0f));
			if (ImGui::InputText("##terminal_input", m_InputBuffer, sizeof(m_InputBuffer), inputFlags, historyCallback, this)) {
				ProcessTerminalInput();
				m_ReclaimFocus = true;
			}
		}

		// Keep focus on input
		if (m_ReclaimFocus) {
			ImGui::SetKeyboardFocusHere(-1);
			m_ReclaimFocus = false;
		}

		ImGui::PopItemWidth();
	}

	void TerminalTab::ProcessTerminalInput() {
		std::string command = m_InputBuffer;

		if (command.empty())
			return;

		// Add to history
		m_CommandHistory.push_back(command);
		m_HistoryPos = -1;

		// Clear input
		memset(m_InputBuffer, 0, sizeof(m_InputBuffer));

		// Send to process
		SendCommand(command);
	}

	// ========== ConsolePanel Implementation ==========

	ConsolePanel::ConsolePanel() {
		s_Instance = this;

		// Create default tab
		AddTab("Main");

		// Register built-in commands
		RegisterBuiltInCommands();

		// Connect to engine logging system
		Log::SetLogCallback([this](LogCallbackLevel level, const std::string& message, const std::string& category) {
			OnEngineLog(level, message, category);
			});

		AddLog("Console initialized. Type 'help' for available commands.", LogLevel::Info, "System");
	}

	ConsolePanel::~ConsolePanel() {
		// Disconnect from engine logging system
		Log::ClearLogCallback();

		if (s_Instance == this) {
			s_Instance = nullptr;
		}
	}

	ConsolePanel& ConsolePanel::Get() {
		if (!s_Instance) {
			static ConsolePanel instance;
			return instance;
		}
		return *s_Instance;
	}

	void ConsolePanel::OnEngineLog(LogCallbackLevel level, const std::string& message, const std::string& category) {
		if (!m_EngineLogForwarding) return;

		// Convert LogCallbackLevel to LogLevel
		LogLevel logLevel;

		// Check for special categories first
		if (category == "Script" || message.find("[Script]") != std::string::npos) {
			if (level == LogCallbackLevel::Error || level == LogCallbackLevel::Critical) {
				logLevel = LogLevel::ScriptError;
			}
			else if (level == LogCallbackLevel::Warn) {
				logLevel = LogLevel::ScriptWarning;
			}
			else {
				logLevel = LogLevel::ScriptInfo;
			}
		}
		else if (category == "Compiler" || message.find("[Compiler]") != std::string::npos) {
			if (message.find("error") != std::string::npos || message.find("Error") != std::string::npos) {
				logLevel = LogLevel::CompileError;
			}
			else if (message.find("warning") != std::string::npos || message.find("Warning") != std::string::npos) {
				logLevel = LogLevel::CompileWarning;
			}
			else if (message.find("Compiling") != std::string::npos || message.find("===") != std::string::npos) {
				logLevel = LogLevel::CompileStart;
			}
			else if (message.find("successfully") != std::string::npos || message.find("compiled") != std::string::npos) {
				logLevel = LogLevel::CompileSuccess;
			}
			else {
				logLevel = LogLevel::Info;
			}
		}
		else {
			// Standard level conversion
			switch (level) {
			case LogCallbackLevel::Trace: logLevel = LogLevel::Trace; break;
			case LogCallbackLevel::Debug: logLevel = LogLevel::Trace; break;
			case LogCallbackLevel::Info:  logLevel = LogLevel::Info; break;
			case LogCallbackLevel::Warn:  logLevel = LogLevel::Warning; break;
			case LogCallbackLevel::Error: logLevel = LogLevel::Error; break;
			case LogCallbackLevel::Critical: logLevel = LogLevel::Critical; break;
			default: logLevel = LogLevel::Info; break;
			}
		}

		AddLog(message, logLevel, category);
	}

	void ConsolePanel::SetEngineLogForwarding(bool enabled) {
		m_EngineLogForwarding = enabled;
	}

	void ConsolePanel::OnImGuiRender() {
		using namespace UI;

		EditorLayouts::Place("Console");
		if (!BeginPanel("Console")) {
			EndPanel();
			return;
		}

		// (a single log has no need of a tab: the menu makes more)
		if (m_Tabs.size() > 1) DrawTabBar();

		if (ConsoleTab* tab = GetActiveTab()) {
			if (tab->IsTerminal()) {
				if (BeginChild("##TabContent", Size(0, 0), false)) tab->Draw();
				EndChild();
			}
			else {
				tab->GetOutput().RenderFilterBar([this] { DrawActions(); }, 50.0f);
				if (BeginChild("##TabContent", Size(0, -ImGui::GetFrameHeightWithSpacing()), false)) tab->Draw();
				EndChild();
				DrawCommandInput();
			}
		}

		EndPanel();
	}

	void ConsolePanel::DrawNewTabItems() {
		using namespace UI;
		if (ContextMenu::Item("New Log", Icon::List)) AddTab("Log " + std::to_string(m_Tabs.size() + 1));
		if (ContextMenu::Item("PowerShell", Icon::AssetScript)) AddTerminalTab("PowerShell", GetTerminalWorkingDirectory(), TerminalType::PowerShell);
		if (ContextMenu::Item("Command Prompt", Icon::AssetScript)) AddTerminalTab("CMD", GetTerminalWorkingDirectory(), TerminalType::CMD);
	}

	void ConsolePanel::DrawTabBar() {
		using namespace UI;

		if (BeginTabBar("##console_tabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll)) {
			for (int i = 0; i < (int)m_Tabs.size(); i++) {
				bool open = true;

				if (ImGui::BeginTabItem(m_Tabs[i]->GetName().c_str(), &open, m_SelectTab == i ? ImGuiTabItemFlags_SetSelected : 0)) {
					m_ActiveTabIndex = i;
					m_Tabs[i]->SetActive(true);
					ImGui::EndTabItem();
				}
				else {
					m_Tabs[i]->SetActive(false);
				}
				if (m_SelectTab == i) m_SelectTab = -1;

				if (!open && m_Tabs.size() > 1) {
					m_Tabs.erase(m_Tabs.begin() + i);
					if (m_ActiveTabIndex >= i && m_ActiveTabIndex > 0)
						m_ActiveTabIndex--;
					i--;
				}
			}

			if (TabButton("+")) OpenPopup("AddTabPopup");
			if (ContextMenu::Begin("AddTabPopup")) {
				DrawNewTabItems();
				ContextMenu::End();
			}

			EndTabBar();
		}
	}

	void ConsolePanel::DrawActions() {
		using namespace UI;
		IconButtonProps button;
		button.Size = 23.0f;
		button.Tooltip = "Clear";
		if (IconButton("##clear", Icon::Trash, button)) if (ConsoleTab* tab = GetActiveTab()) tab->Clear();
		ImGui::SameLine();
		button.Tooltip = "Options, terminals and export";
		if (IconButton("##menu", Icon::Settings, button)) ImGui::OpenPopup("ConsoleMenu");
		if (ContextMenu::Begin("ConsoleMenu")) {
			if (ConsoleTab* tab = GetActiveTab()) tab->GetOutput().DrawMenuItems();
			if (ContextMenu::Item("Export What Is Shown...", Icon::File)) ExportShown();
			if (ContextMenu::Item("List the Commands", Icon::Search)) ExecuteCommand("help");
			ContextMenu::Section("New Tab");
			DrawNewTabItems();
			ContextMenu::End();
		}
	}

	void ConsolePanel::ExportShown() {
		std::string path = FileDialogs::SaveFile("Text (*.txt)\0*.txt\0");
		ConsoleTab* tab = GetActiveTab();
		if (path.empty() || !tab) return;
		if (std::filesystem::path(path).extension().empty()) path += ".txt";
		const int lines = tab->GetOutput().Save(path);
		if (lines < 0) AddLog("Could not write " + path, LogLevel::Error, "System");
		else AddLog(std::to_string(lines) + " lines written to " + path, LogLevel::Info, "System");
	}

	void ConsolePanel::DrawCommandInput() {
		using namespace UI;

		ImGui::PushItemWidth(-1);

		ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue |
			ImGuiInputTextFlags_CallbackHistory |
			ImGuiInputTextFlags_CallbackCompletion;

		auto inputCallback = [](ImGuiInputTextCallbackData* data) -> int {
			ConsolePanel* console = (ConsolePanel*)data->UserData;

			switch (data->EventFlag) {
			case ImGuiInputTextFlags_CallbackHistory: {
				int prevHistoryPos = console->m_HistoryPos;
				if (data->EventKey == ImGuiKey_UpArrow) {
					if (console->m_HistoryPos == -1)
						console->m_HistoryPos = (int)console->m_CommandHistory.size() - 1;
					else if (console->m_HistoryPos > 0)
						console->m_HistoryPos--;
				}
				else if (data->EventKey == ImGuiKey_DownArrow) {
					if (console->m_HistoryPos != -1) {
						console->m_HistoryPos++;
						if (console->m_HistoryPos >= (int)console->m_CommandHistory.size())
							console->m_HistoryPos = -1;
					}
				}

				if (prevHistoryPos != console->m_HistoryPos) {
					const char* historyStr = (console->m_HistoryPos >= 0) ? console->m_CommandHistory[console->m_HistoryPos].c_str() : "";
					data->DeleteChars(0, data->BufTextLen);
					data->InsertChars(0, historyStr);
				}
				break;
			}
			case ImGuiInputTextFlags_CallbackCompletion: {
				console->AutoComplete(data);
				break;
			}
			}
			return 0;
			};

		if (ImGui::InputTextWithHint("##input", "Command... (Tab completes it)", m_InputBuffer, sizeof(m_InputBuffer), inputFlags, inputCallback, (void*)this)) {
			ProcessInput();
			m_ReclaimFocus = true;
		}

		if (ImGui::IsItemActive()) DrawSuggestions();

		if (m_ReclaimFocus) {
			ImGui::SetKeyboardFocusHere(-1);
			m_ReclaimFocus = false;
		}

		ImGui::PopItemWidth();
	}

	void ConsolePanel::DrawSuggestions() {
		const std::string text = m_InputBuffer;
		if (text.empty()) return;
		const auto found = CommandsLike(text.substr(0, text.find(' ')));
		if (found.empty()) return;
		constexpr size_t kMost = 8;
		ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y - 4.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
		if (ImGui::BeginTooltip()) {
			// (with its arguments once it is written)
			const auto known = m_Commands.find(found[0].first);
			if (found.size() == 1 && known != m_Commands.end() && !known->second.Usage.empty()) ImGui::TextUnformatted(known->second.Usage.c_str());
			else for (size_t i = 0; i < std::min(found.size(), kMost); i++) {
				ImGui::TextUnformatted(found[i].first.c_str());
				ImGui::SameLine(110.0f);
				ImGui::TextDisabled("%s", found[i].second.c_str());
			}
			if (found.size() > kMost) ImGui::TextDisabled("and %d more", static_cast<int>(found.size() - kMost));
			if (found.size() == 1) ImGui::TextDisabled("%s", found[0].second.c_str());
			ImGui::EndTooltip();
		}
	}

	void ConsolePanel::ProcessInput() {
		std::string command = m_InputBuffer;
		if (command.empty())
			return;

		// Add to history
		m_CommandHistory.push_back(command);
		m_HistoryPos = -1;

		// Echo command
		AddLog("> " + command, LogLevel::Info, "Command");

		// Clear input
		memset(m_InputBuffer, 0, sizeof(m_InputBuffer));

		// Execute
		ExecuteCommand(command);
	}

	std::vector<std::pair<std::string, std::string>> ConsolePanel::CommandsLike(const std::string& text) const {
		std::vector<std::pair<std::string, std::string>> found;
		for (const auto& [name, command] : m_Commands) if (name.rfind(text, 0) == 0) found.emplace_back(name, command.Description);
		for (const Plugins::Command& command : Plugins::GetCommands()) if (command.Name.rfind(text, 0) == 0) found.emplace_back(command.Name, command.Help);
		return found;
	}

	void ConsolePanel::AutoComplete(ImGuiInputTextCallbackData* data) {
		const std::string text(data->Buf, data->BufTextLen);
		if (text.empty() || text.find(' ') != std::string::npos) return;
		const auto found = CommandsLike(text);
		if (found.empty()) return;
		// As far as all of them say the same
		std::string common = found[0].first;
		for (const auto& [name, help] : found) {
			size_t same = 0;
			while (same < common.size() && same < name.size() && common[same] == name[same]) same++;
			common.resize(same);
		}
		if (found.size() == 1) common += ' ';
		data->DeleteChars(0, data->BufTextLen);
		data->InsertChars(0, common.c_str());
	}

	std::vector<std::string> ConsolePanel::ParseCommandLine(const std::string& commandLine) {
		std::vector<std::string> args;
		std::stringstream ss(commandLine);
		std::string arg;

		while (ss >> arg) {
			args.push_back(arg);
		}

		return args;
	}

	std::filesystem::path ConsolePanel::GetTerminalWorkingDirectory() const {
		// Priority 1: Use active project's asset directory
		if (auto project = Project::GetActive()) {
			const auto& assetDir = project->GetAssetDirectory();
			if (!assetDir.empty() && std::filesystem::exists(assetDir)) {
				return assetDir;
			}
			const auto& projectDir = project->GetProjectDirectory();
			if (!projectDir.empty() && std::filesystem::exists(projectDir)) {
				return projectDir;
			}
		}

		// Priority 2: Use manually set project directory
		if (!m_ProjectDirectory.empty() && std::filesystem::exists(m_ProjectDirectory)) {
			return m_ProjectDirectory;
		}

		// Priority 3: Fallback to current working directory
		return std::filesystem::current_path();
	}

	void ConsolePanel::AddTab(const std::string& name) {
		m_Tabs.push_back(std::make_shared<ConsoleTab>(name));
		m_ActiveTabIndex = m_SelectTab = (int)m_Tabs.size() - 1;
	}

	void ConsolePanel::AddTerminalTab(const std::string& name, const std::filesystem::path& workingDirectory, TerminalType type) {
		m_Tabs.push_back(std::make_shared<TerminalTab>(name, workingDirectory, type));
		m_ActiveTabIndex = m_SelectTab = (int)m_Tabs.size() - 1;
	}

	void ConsolePanel::RemoveTab(const std::string& name) {
		for (int i = 0; i < (int)m_Tabs.size(); i++) {
			if (m_Tabs[i]->GetName() == name) {
				m_Tabs.erase(m_Tabs.begin() + i);
				if (m_ActiveTabIndex >= i && m_ActiveTabIndex > 0)
					m_ActiveTabIndex--;
				break;
			}
		}
	}

	void ConsolePanel::SwitchToTab(const std::string& name) {
		for (int i = 0; i < (int)m_Tabs.size(); i++) {
			if (m_Tabs[i]->GetName() == name) {
				m_ActiveTabIndex = m_SelectTab = i;
				break;
			}
		}
	}

	ConsoleTab* ConsolePanel::GetActiveTab() {
		if (m_ActiveTabIndex >= 0 && m_ActiveTabIndex < (int)m_Tabs.size())
			return m_Tabs[m_ActiveTabIndex].get();
		return nullptr;
	}

	void ConsolePanel::AddLog(const std::string& message, LogLevel level, const std::string& category) {
		if (auto* tab = GetActiveTab()) {
			tab->AddLog(message, level, category);
		}
	}

	void ConsolePanel::Clear() {
		for (auto& tab : m_Tabs)
			tab->Clear();
	}

	// ============================================================================
	// SCRIPT LOGGING API
	// ============================================================================

	void ConsolePanel::AddScriptLog(const std::string& message, LogLevel level) {
		AddLog(message, level, "Script");
	}

	// ============================================================================
	// COMPILATION LOGGING API
	// ============================================================================

	void ConsolePanel::AddCompileLog(const std::string& message, bool isError, bool isWarning) {
		LogLevel level = LogLevel::CompileSuccess;
		if (isError) level = LogLevel::CompileError;
		else if (isWarning) level = LogLevel::CompileWarning;

		AddLog(message, level, "Compiler");
	}

	void ConsolePanel::AddCompileStart(const std::string& scriptName) {
		AddLog("Compiling: " + scriptName + "...", LogLevel::CompileStart, "Compiler");
	}

	void ConsolePanel::AddCompileSuccess(const std::string& scriptName) {
		AddLog("Successfully compiled: " + scriptName, LogLevel::CompileSuccess, "Compiler");
	}

	void ConsolePanel::AddCompileError(const std::string& scriptName, const std::string& error) {
		AddLog("Compilation failed: " + scriptName, LogLevel::CompileError, "Compiler");
		AddLog("  Error: " + error, LogLevel::CompileError, "Compiler");
	}

	// ============================================================================
	// COMMAND SYSTEM
	// ============================================================================

	void ConsolePanel::RegisterCommand(const std::string& name, const std::string& description, const std::string& usage, CommandCallback callback) {
		ConsoleCommand cmd;
		cmd.Name = name;
		cmd.Description = description;
		cmd.Usage = usage;
		cmd.Callback = callback;
		m_Commands[name] = cmd;
	}

	void ConsolePanel::ExecuteCommand(const std::string& commandLine) {
		auto args = ParseCommandLine(commandLine);
		if (args.empty())
			return;

		std::string cmdName = args[0];
		args.erase(args.begin());

		auto it = m_Commands.find(cmdName);
		std::string answer;
		if (it != m_Commands.end()) {
			it->second.Callback(args);
		}
		else if (Plugins::RunCommand(commandLine, answer)) {
			AddLog(answer, LogLevel::Info, "Command");   // a plugin's command
		}
		else {
			AddLog("Unknown command: " + cmdName + ". Type 'help' for available commands.", LogLevel::Error, "Command");
		}
	}

	void ConsolePanel::RegisterBuiltInCommands() {
		RegisterCommand("help", "Show available commands", "help [command]",
			[this](const std::vector<std::string>& args) { CmdHelp(args); });

		RegisterCommand("clear", "Clear the console", "clear",
			[this](const std::vector<std::string>& args) { CmdClear(args); });

		RegisterCommand("echo", "Print a message", "echo <message>",
			[this](const std::vector<std::string>& args) { CmdEcho(args); });

		RegisterCommand("history", "Show command history", "history",
			[this](const std::vector<std::string>& args) { CmdHistory(args); });

		RegisterCommand("script", "Run the commands of a text file, one per line", "script <file, from the assets folder>",
			[this](const std::vector<std::string>& args) { CmdScript(args); });
	}

	void ConsolePanel::CmdHelp(const std::vector<std::string>& args) {
		if (args.empty()) {
			AddLog("Available commands:", LogLevel::Info, "Help");
			for (const auto& [name, cmd] : m_Commands) {
				AddLog("  " + name + " - " + cmd.Description, LogLevel::Info, "Help");
			}
			for (const Plugins::Command& c : Plugins::GetCommands())
				AddLog("  " + c.Name + " - " + c.Help + " (" + c.Plugin + ")", LogLevel::Info, "Help");
		}
		else {
			auto it = m_Commands.find(args[0]);
			if (it != m_Commands.end()) {
				AddLog(it->second.Name + ": " + it->second.Description, LogLevel::Info, "Help");
				if (!it->second.Usage.empty())
					AddLog("Usage: " + it->second.Usage, LogLevel::Info, "Help");
			}
			else {
				AddLog("Unknown command: " + args[0], LogLevel::Error, "Help");
			}
		}
	}

	void ConsolePanel::CmdClear(const std::vector<std::string>& args) {
		if (auto* tab = GetActiveTab()) {
			tab->Clear();
		}
	}

	void ConsolePanel::CmdEcho(const std::vector<std::string>& args) {
		std::string message;
		for (const auto& arg : args) {
			message += arg + " ";
		}
		AddLog(message, LogLevel::Info, "Echo");
	}

	void ConsolePanel::CmdHistory(const std::vector<std::string>& args) {
		AddLog("Command history:", LogLevel::Info, "History");
		for (int i = 0; i < (int)m_CommandHistory.size(); i++) {
			AddLog("  " + std::to_string(i + 1) + ": " + m_CommandHistory[i], LogLevel::Info, "History");
		}
	}

	void ConsolePanel::CmdScript(const std::vector<std::string>& args) {
		if (args.empty()) {
			AddLog("Usage: script <filename>", LogLevel::Warning, "Script");
			return;
		}

		static int s_Depth = 0;   // (one that runs itself)
		std::string name = args[0];
		for (size_t i = 1; i < args.size(); i++) name += " " + args[i];
		std::ifstream file(GetTerminalWorkingDirectory() / name);
		if (!file || s_Depth > 8) {
			AddLog(file ? "Too many scripts inside others: " + name : "There is no file " + name, LogLevel::Error, "Command");
			return;
		}
		s_Depth++;
		for (std::string line; std::getline(file, line);) {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (line.empty() || line[0] == '#') continue;
			AddLog("> " + line, LogLevel::Info, "Command");
			ExecuteCommand(line);
		}
		s_Depth--;
	}
}
