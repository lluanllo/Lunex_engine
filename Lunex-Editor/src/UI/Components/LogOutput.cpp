/**
 * @file LogOutput.cpp
 * @brief Implementation of LogOutput component
 */

#include "stpch.h"
#include "LogOutput.h"
#include "UI/Controls/ValueSlider.h"
#include "ImGui/ImGuiLayer.h"
#include <algorithm>
#include <fstream>

namespace Lunex::UI {

	LogOutput::LogOutput() {
		// Initialize default categories
		m_Categories.push_back("All");
		m_Categories.push_back("General");
		m_Categories.push_back("System");
		m_Categories.push_back("Scripting");
		m_Categories.push_back("Compiler");
		m_Categories.push_back("Renderer");
		m_Categories.push_back("Physics");
		m_Categories.push_back("Audio");
	}

	void LogOutput::AddMessage(const LogMessage& message) {
		std::lock_guard<std::mutex> lock(m_Mutex);
		const float now = static_cast<float>(ImGui::GetTime());
		m_Counts[KindOf(message.Level)]++;
		m_ScrollToBottom = true;

		// The same thing again: one line with how many times
		if (!m_Messages.empty()) {
			LogMessage& last = m_Messages.back();
			if (last.Level == message.Level && last.Message == message.Message && last.Category == message.Category) {
				last.Repeats++;
				last.Timestamp = now;
				last.Height = 0.0f;
				return;
			}
		}
		m_Messages.push_back(message);
		m_Messages.back().Timestamp = now;
		if (std::find(m_Categories.begin(), m_Categories.end(), message.Category) == m_Categories.end()) m_Categories.push_back(message.Category);

		// The oldest go, many at once (each time moves all the others)
		if (m_Messages.size() > MAX_MESSAGES) {
			const auto end = m_Messages.begin() + (m_Messages.size() - MAX_MESSAGES + MAX_MESSAGES / 10);
			for (auto it = m_Messages.begin(); it != end; ++it) m_Counts[KindOf(it->Level)] -= it->Repeats + 1;
			m_Messages.erase(m_Messages.begin(), end);
		}
	}

	void LogOutput::AddMessage(const std::string& message, LogLevel level, const std::string& category) {
		AddMessage(LogMessage(message, level, category));
	}

	void LogOutput::Clear() {
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Messages.clear();
		std::fill(std::begin(m_Counts), std::end(m_Counts), 0);
	}

	int LogOutput::Save(const std::filesystem::path& path) const {
		std::lock_guard<std::mutex> lock(m_Mutex);
		std::ofstream out(path);
		if (!out) return -1;
		int lines = 0;
		for (const LogMessage& msg : m_Messages) {
			if (!PassesFilters(msg)) continue;
			char time[32];
			snprintf(time, sizeof(time), "%.2f", msg.Timestamp);
			out << time << ' ' << GetLogLevelIcon(msg.Level) << " [" << msg.Category << "] " << msg.Message;
			if (msg.Repeats > 0) out << " (x" << msg.Repeats + 1 << ')';
			out << '\n';
			lines++;
		}
		return out.good() ? lines : -1;
	}

	LogOutput::Kind LogOutput::KindOf(LogLevel level) {
		switch (level) {
			case LogLevel::Trace: return Trace;
			case LogLevel::Info: return Info;
			case LogLevel::Warning: return Warnings;
			case LogLevel::Error: case LogLevel::Critical: return Errors;
			default: return IsScriptLevel(level) ? Script : Compile;
		}
	}

	bool& LogOutput::Shown(int kind) {
		bool* shown[KindCount] = { &m_Filters.ShowTrace, &m_Filters.ShowInfo, &m_Filters.ShowWarning, &m_Filters.ShowError,
			&m_Filters.ShowScriptMessages, &m_Filters.ShowCompileMessages };
		return *shown[kind];
	}

	void LogOutput::AddCategory(const std::string& category) {
		std::lock_guard<std::mutex> lock(m_Mutex);
		if (std::find(m_Categories.begin(), m_Categories.end(), category) == m_Categories.end()) {
			m_Categories.push_back(category);
		}
	}

	void LogOutput::Render() {
		RenderFilterBar();
		RenderMessages();
	}

	void LogOutput::RenderFilterBar() {
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, 2));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 4));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, m_Style.FilterBarBg.ToImVec4());
		if (ImGui::BeginChild("##LogFilters", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar)) {
			int counts[KindCount];
			{
				std::lock_guard<std::mutex> lock(m_Mutex);
				std::copy(std::begin(m_Counts), std::end(m_Counts), counts);
			}
			// The search first, with a row of its own when the panel is narrow; what does not fit goes to the next row
			const float room = ImGui::GetContentRegionAvail().x;
			ImGui::SetNextItemWidth(room < 620.0f ? -FLT_MIN : 220.0f);
			ImGui::InputTextWithHint("##SearchFilter", "Search...", m_Filters.SearchFilter, sizeof(m_Filters.SearchFilter));
			const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
			auto next = [&](float width) {
				ImGui::SameLine();
				if (ImGui::GetCursorScreenPos().x + width > right) ImGui::NewLine();
			};
			const char* names[KindCount] = { "Trace", "Info", "Warnings", "Errors", "Script", "Compile" };
			const LogLevel levels[KindCount] = { LogLevel::Trace, LogLevel::Info, LogLevel::Warning, LogLevel::Error, LogLevel::ScriptInfo, LogLevel::CompileSuccess };
			for (int i = 0; i < KindCount; i++) {
				char label[64];
				if (counts[i] > 0) snprintf(label, sizeof(label), "%s %d###%s", names[i], counts[i], names[i]);
				else snprintf(label, sizeof(label), "%s###%s", names[i], names[i]);
				next(ImGui::CalcTextSize(label, nullptr, true).x + 12.0f);
				bool& shown = Shown(i);
				ImGui::PushStyleColor(ImGuiCol_Text, shown ? GetLogLevelColor(levels[i]).ToImVec4() : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				ImGui::PushStyleColor(ImGuiCol_Button, shown ? ImGui::GetStyleColorVec4(ImGuiCol_FrameBg) : ImVec4(0, 0, 0, 0));
				if (ImGui::Button(label)) shown = !shown;
				ImGui::PopStyleColor(2);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip(shown ? "Shown: click to hide them" : "Hidden: click to show them");
			}
			next(120.0f);
			ImGui::SetNextItemWidth(120.0f);
			if (ImGui::BeginCombo("##CategoryFilter", m_Filters.CategoryFilter.c_str())) {
				std::lock_guard<std::mutex> lock(m_Mutex);
				for (const auto& category : m_Categories)
					if (ImGui::Selectable(category.c_str(), m_Filters.CategoryFilter == category)) m_Filters.CategoryFilter = category;
				ImGui::EndCombo();
			}
			next(ImGui::CalcTextSize("Follow").x + 30.0f);
			UI::Checkbox("Follow", &m_Filters.AutoScroll);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Go to the newest line as it comes, unless you scrolled up");
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(2);
	}

	void LogOutput::RenderMessages() {
		ImGui::PushStyleColor(ImGuiCol_ChildBg, m_Style.Background.ToImVec4());
		
		ImGui::PushFont(ImGuiLayer::Fonts().Mono, 0.0f);
		if (ImGui::BeginChild("##LogMessages", ImVec2(0, 0), false)) {
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, m_Style.MessageSpacing));
			
			std::lock_guard<std::mutex> lock(m_Mutex);
			
			// Only what is on screen is drawn; the rest leaves the room it took the last time (lines wrap: not all the same)
			const float width = ImGui::GetContentRegionAvail().x;
			if (std::abs(width - m_DrawnWidth) > 0.5f) {
				m_DrawnWidth = width;
				for (auto& msg : m_Messages) msg.Height = 0.0f;
			}
			// (reading what came before: new lines do not take the view away)
			const bool atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f;
			const float top = ImGui::GetScrollY() - 100.0f, bottom = ImGui::GetScrollY() + ImGui::GetWindowHeight() + 100.0f;
			float y = ImGui::GetCursorPosY(), skipped = 0.0f;
			auto flush = [&] {
				if (skipped <= 0.0f) return;
				ImGui::SetCursorPosY(y);
				skipped = 0.0f;
			};
			for (size_t i = 0; i < m_Messages.size(); i++) {
				auto& msg = m_Messages[i];
				if (!PassesFilters(msg)) continue;
				if (msg.Height > 0.0f && (y + msg.Height < top || y > bottom)) { y += msg.Height; skipped += msg.Height; continue; }
				flush();
				DrawLogMessage(msg, (int)i);
				msg.Height = ImGui::GetCursorPosY() - y;
				y = ImGui::GetCursorPosY();
			}
			if (skipped > 0.0f) { flush(); ImGui::Dummy(ImVec2(0.0f, 0.0f)); }
			
			if (m_ScrollToBottom && m_Filters.AutoScroll && atEnd) ImGui::SetScrollHereY(1.0f);
			m_ScrollToBottom = false;
			
			ImGui::PopStyleVar();
		}
		ImGui::EndChild();
		ImGui::PopFont();
		
		ImGui::PopStyleColor();
	}

	void LogOutput::DrawLogMessage(const LogMessage& msg, int index) {
		ImGui::PushID(index);
		
		// Time, level and text; the category only when it is not the engine's (the bar filters by it)
		const Color levelColor = GetLogLevelColor(msg.Level);
		ImGui::BeginGroup();
		ImGui::PushStyleColor(ImGuiCol_Text, m_Style.TimestampColor.ToImVec4());
		ImGui::Text("%.2f", msg.Timestamp);
		ImGui::PopStyleColor();
		ImGui::SameLine();
		ImGui::PushStyleColor(ImGuiCol_Text, levelColor.ToImVec4());
		ImGui::TextUnformatted(GetLogLevelIcon(msg.Level));
		ImGui::PopStyleColor();
		ImGui::SameLine();
		if (msg.Repeats > 0) {
			ImGui::PushStyleColor(ImGuiCol_Text, m_Style.WarningColor.ToImVec4());
			ImGui::Text("x%d", msg.Repeats + 1);
			ImGui::PopStyleColor();
			ImGui::SameLine();
		}
		if (msg.Category != "Engine" && msg.Category != "General") {
			ImGui::PushStyleColor(ImGuiCol_Text, m_Style.CategoryColor.ToImVec4());
			ImGui::Text("[%s]", msg.Category.c_str());
			ImGui::PopStyleColor();
			ImGui::SameLine();
		}
		ImGui::PushStyleColor(ImGuiCol_Text, levelColor.ToImVec4());
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextUnformatted(msg.Message.c_str(), msg.Message.c_str() + msg.Message.size());
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
		ImGui::EndGroup();
		if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) ImGui::OpenPopup("line");
		if (ImGui::BeginPopup("line")) {
			if (ImGui::MenuItem("Copy")) ImGui::SetClipboardText(msg.Message.c_str());
			if (ImGui::MenuItem("Show only messages like this")) {
				const std::string start = msg.Message.substr(0, std::min<size_t>(msg.Message.find_first_of(":'\"0123456789"), 40));
				snprintf(m_Filters.SearchFilter, sizeof(m_Filters.SearchFilter), "%s", start.c_str());
			}
			ImGui::EndPopup();
		}

		ImGui::PopID();
	}

	bool LogOutput::PassesFilters(const LogMessage& msg) const {
		if (!const_cast<LogOutput*>(this)->Shown(KindOf(msg.Level))) return false;

		// Category filter
		if (m_Filters.CategoryFilter != "All" && msg.Category != m_Filters.CategoryFilter) {
			return false;
		}
		
		// Search filter
		if (m_Filters.SearchFilter[0] != '\0') {
			std::string msgLower = msg.Message;
			std::string filterLower = m_Filters.SearchFilter;
			std::transform(msgLower.begin(), msgLower.end(), msgLower.begin(), ::tolower);
			std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(), ::tolower);
			
			if (msgLower.find(filterLower) == std::string::npos) {
				return false;
			}
		}
		
		return true;
	}

	Color LogOutput::GetLogLevelColor(LogLevel level) const {
		switch (level) {
			case LogLevel::Trace:          return m_Style.TraceColor;
			case LogLevel::Info:           return m_Style.InfoColor;
			case LogLevel::Warning:        return m_Style.WarningColor;
			case LogLevel::Error:          return m_Style.ErrorColor;
			case LogLevel::Critical:       return m_Style.CriticalColor;
			case LogLevel::ScriptInfo:     return m_Style.ScriptInfoColor;
			case LogLevel::ScriptWarning:  return m_Style.ScriptWarningColor;
			case LogLevel::ScriptError:    return m_Style.ScriptErrorColor;
			case LogLevel::CompileStart:   return m_Style.CompileStartColor;
			case LogLevel::CompileSuccess: return m_Style.CompileSuccessColor;
			case LogLevel::CompileError:   return m_Style.CompileErrorColor;
			case LogLevel::CompileWarning: return m_Style.CompileWarningColor;
		}
		return m_Style.InfoColor;
	}

	const char* LogOutput::GetLogLevelIcon(LogLevel level) const {
		switch (level) {
			case LogLevel::Trace:          return "[T]";
			case LogLevel::Info:           return "[I]";
			case LogLevel::Warning:        return "[W]";
			case LogLevel::Error:          return "[E]";
			case LogLevel::Critical:       return "[!]";
			case LogLevel::ScriptInfo:     return "[S]";
			case LogLevel::ScriptWarning:  return "[SW]";
			case LogLevel::ScriptError:    return "[SE]";
			case LogLevel::CompileStart:   return "[>>]";
			case LogLevel::CompileSuccess: return "[OK]";
			case LogLevel::CompileError:   return "[CE]";
			case LogLevel::CompileWarning: return "[CW]";
		}
		return "[?]";
	}

	const char* LogOutput::GetLogLevelName(LogLevel level) const {
		switch (level) {
			case LogLevel::Trace:          return "Trace";
			case LogLevel::Info:           return "Info";
			case LogLevel::Warning:        return "Warning";
			case LogLevel::Error:          return "Error";
			case LogLevel::Critical:       return "Critical";
			case LogLevel::ScriptInfo:     return "Script";
			case LogLevel::ScriptWarning:  return "Script Warning";
			case LogLevel::ScriptError:    return "Script Error";
			case LogLevel::CompileStart:   return "Compiling";
			case LogLevel::CompileSuccess: return "Compiled";
			case LogLevel::CompileError:   return "Compile Error";
			case LogLevel::CompileWarning: return "Compile Warning";
		}
		return "Unknown";
	}

} // namespace Lunex::UI
