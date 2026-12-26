/**
 * @file LogOutput.cpp
 * @brief Implementation of LogOutput component
 */

#include "stpch.h"
#include "LogOutput.h"
#include "UI/Controls/ContextMenu.h"
#include "ImGui/ImGuiLayer.h"
#include <algorithm>
#include <fstream>
#include <regex>
#include <sstream>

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

	std::string LogOutput::Shown() const {
		std::ostringstream out;
		for (const LogMessage& msg : m_Messages) {
			if (!PassesFilters(msg)) continue;
			char time[32];
			snprintf(time, sizeof(time), "%.2f", msg.Timestamp);
			out << time << ' ' << GetLogLevelIcon(msg.Level) << " [" << msg.Category << "] " << msg.Message;
			if (msg.Repeats > 0) out << " (x" << msg.Repeats + 1 << ')';
			out << '\n';
		}
		return out.str();
	}

	int LogOutput::Save(const std::filesystem::path& path) const {
		std::lock_guard<std::mutex> lock(m_Mutex);
		std::ofstream out(path);
		if (!out) return -1;
		const std::string text = Shown();
		out << text;
		return out.good() ? static_cast<int>(std::count(text.begin(), text.end(), '\n')) : -1;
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

	namespace {
		// A switch with a dot of its colour and how many there are. Its name too when there is room
		std::string ChipText(const char* name, int count, bool named) {
			const std::string number = count > 9999 ? std::to_string(count / 1000) + "k" : std::to_string(count);
			return named ? std::string(name) + "  " + number : number;
		}
		float ChipWidth(const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x + 28.0f; }

		bool Chip(const char* name, const std::string& text, const Color& color, bool on, bool any) {
			const ImVec2 at = ImGui::GetCursorScreenPos(), size(ChipWidth(text), ImGui::GetFrameHeight());
			const bool pressed = ImGui::InvisibleButton(name, size);
			const bool hovered = ImGui::IsItemHovered();
			ImDrawList* list = ImGui::GetWindowDrawList();
			const float middle = at.y + size.y * 0.5f, round = size.y * 0.5f;
			if (on || hovered) list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), round);
			ImVec4 dot = color.ToImVec4();
			if (!on) dot.w = 0.35f;
			if (on) list->AddCircleFilled(ImVec2(at.x + 11.0f, middle), 3.5f, ImGui::GetColorU32(dot));
			else list->AddCircle(ImVec2(at.x + 11.0f, middle), 3.5f, ImGui::GetColorU32(dot), 0, 1.5f);
			list->AddText(ImVec2(at.x + 20.0f, middle - ImGui::GetFontSize() * 0.5f), ImGui::GetColorU32(on && any ? ImGuiCol_Text : ImGuiCol_TextDisabled), text.c_str());
			if (hovered) ImGui::SetTooltip(on ? "%s: shown, click to hide them" : "%s: hidden, click to show them", name);
			return pressed;
		}

		// "C:/a/b.cpp(12)", "b.lushader(12)" or "C:/a/b.cpp:12"
		bool SourceIn(const std::string& text, std::string& file, int& line) {
			static const std::regex place(R"(((?:[A-Za-z]:[\\/])?[^:*?"<>|()\n]*\.(?:cpp|h|hpp|lushader|glsl))(?:\((\d+)|:(\d+)))");
			std::smatch match;
			if (!std::regex_search(text, match, place)) return false;
			file = match[1].str();
			file.erase(0, file.find_first_not_of(" \t"));
			line = std::atoi((match[2].matched ? match[2] : match[3]).str().c_str());
			return true;
		}
	}

	void LogOutput::RenderFilterBar(const std::function<void()>& actions, float actionsWidth) {
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 4));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 4));
		int counts[KindCount];
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			std::copy(std::begin(m_Counts), std::end(m_Counts), counts);
		}
		static const char* names[KindCount] = { "Trace", "Info", "Warnings", "Errors", "Script", "Compile" };
		static constexpr LogLevel levels[KindCount] = { LogLevel::Trace, LogLevel::Info, LogLevel::Warning, LogLevel::Error, LogLevel::ScriptInfo, LogLevel::CompileSuccess };
		const float room = ImGui::GetContentRegionAvail().x, left = ImGui::GetCursorPosX(), gap = 4.0f;
		const bool byCategory = m_Filters.CategoryFilter != "All";
		// (those of scripts and compilations only when there are any)
		const auto there = [&](int i) { return counts[i] > 0 || i == Info || i == Warnings || i == Errors; };
		const auto chips = [&](bool named) {
			float width = byCategory ? ChipWidth(m_Filters.CategoryFilter) + gap : 0.0f;
			for (int i = 0; i < KindCount; i++) if (there(i)) width += ChipWidth(ChipText(names[i], counts[i], named)) + gap;
			return width;
		};
		// One row when they all fit, with their names or without them; else the search has its own
		constexpr float kSearch = 160.0f;
		const float rest = room - actionsWidth - gap * 2.0f;
		const bool named = kSearch + chips(true) <= rest || (kSearch + chips(false) > rest && chips(true) <= room);
		const float width = chips(named);
		const bool oneRow = kSearch + width <= rest;
		ImGui::SetNextItemWidth(oneRow ? std::min(rest - width, 360.0f) : std::max(rest, 40.0f));
		ImGui::InputTextWithHint("##SearchFilter", "Search messages...", m_Filters.SearchFilter, sizeof(m_Filters.SearchFilter));
		const auto drawActions = [&] {
			if (!actions) return;
			ImGui::SameLine(left + room - actionsWidth);
			actions();
		};
		if (!oneRow) drawActions();
		float x = 0.0f;
		const auto place = [&](float chip) {
			if (oneRow || (x > 0.0f && x + chip <= room)) ImGui::SameLine();
			else x = 0.0f;
			x += chip + gap;
		};
		for (int i = 0; i < KindCount; i++) {
			if (!there(i)) continue;
			const std::string text = ChipText(names[i], counts[i], named);
			place(ChipWidth(text));
			bool& shown = Shown(i);
			if (Chip(names[i], text, GetLogLevelColor(levels[i]), shown, counts[i] > 0)) shown = !shown;
		}
		if (byCategory) {
			place(ChipWidth(m_Filters.CategoryFilter));
			if (Chip("##category", m_Filters.CategoryFilter, m_Style.CategoryColor, true, true)) m_Filters.CategoryFilter = "All";
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Only the messages of %s: click to see them all", m_Filters.CategoryFilter.c_str());
		}
		if (oneRow) drawActions();
		ImGui::PopStyleVar(2);
	}

	void LogOutput::DrawMenuItems() {
		if (ContextMenu::CheckItem("Follow the Newest", Icon::JumpEnd, m_Filters.AutoScroll)) m_Filters.AutoScroll = !m_Filters.AutoScroll;
		if (ContextMenu::Item("Copy What Is Shown", Icon::Duplicate)) {
			std::lock_guard<std::mutex> lock(m_Mutex);
			ImGui::SetClipboardText(Shown().c_str());
		}
		if (ContextMenu::BeginSubmenu("Only From", Icon::List)) {
			std::lock_guard<std::mutex> lock(m_Mutex);
			for (const auto& category : m_Categories)
				if (ImGui::Selectable(category.c_str(), m_Filters.CategoryFilter == category)) m_Filters.CategoryFilter = category;
			ContextMenu::EndSubmenu();
		}
	}

	void LogOutput::RenderMessages() {
		ImGui::PushStyleColor(ImGuiCol_ChildBg, m_Style.Background.ToImVec4());
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 4.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f);
		
		ImGui::PushFont(ImGuiLayer::Fonts().Mono, 0.0f);
		if (ImGui::BeginChild("##LogMessages", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding)) {
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, m_Style.MessageSpacing));
			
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
			char last[32];
			snprintf(last, sizeof(last), "%.2f", m_Messages.empty() ? 0.0f : m_Messages.back().Timestamp);
			const float timeWidth = ImGui::CalcTextSize(last).x;
			bool any = false;
			for (size_t i = 0; i < m_Messages.size(); i++) {
				auto& msg = m_Messages[i];
				if (!PassesFilters(msg)) continue;
				any = true;
				if (msg.Height > 0.0f && (y + msg.Height < top || y > bottom)) { y += msg.Height; skipped += msg.Height; continue; }
				flush();
				DrawLogMessage(msg, (int)i, timeWidth);
				msg.Height = ImGui::GetCursorPosY() - y;
				y = ImGui::GetCursorPosY();
			}
			if (skipped > 0.0f) { flush(); ImGui::Dummy(ImVec2(0.0f, 0.0f)); }
			if (!any) ImGui::TextDisabled(m_Messages.empty() ? "Nothing yet" : "Nothing with these filters");
			
			if (m_ScrollToBottom && m_Filters.AutoScroll && atEnd) ImGui::SetScrollHereY(1.0f);
			m_ScrollToBottom = false;

			// Reading above: back to the newest
			if (!atEnd) {
				const ImVec2 corner(ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().ScrollbarSize - 34.0f, ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - 34.0f);
				ImGui::GetWindowDrawList()->AddRectFilled(corner, ImVec2(corner.x + 26.0f, corner.y + 26.0f), ImGui::GetColorU32(ImGuiCol_PopupBg), 13.0f);
				ImGui::SetCursorScreenPos(corner);
				IconButtonProps button;
				button.Size = 26.0f;
				button.Tooltip = "To the newest message";
				if (IconButton("##newest", Icon::ChevronDown, button)) ImGui::SetScrollY(ImGui::GetScrollMaxY());
			}
			
			ImGui::PopStyleVar();
		}
		ImGui::EndChild();
		ImGui::PopFont();
		
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor();
	}

	void LogOutput::DrawLogMessage(const LogMessage& msg, int index, float timeWidth) {
		ImGui::PushID(index);
		
		// Its time, a mark of its kind and the text; the category only when it is not the engine's (the menu filters by it)
		const Color levelColor = GetLogLevelColor(msg.Level);
		const Kind kind = KindOf(msg.Level);
		const bool wrong = kind == Errors || kind == Warnings || msg.Level == LogLevel::ScriptError || msg.Level == LogLevel::ScriptWarning || msg.Level == LogLevel::CompileError || msg.Level == LogLevel::CompileWarning;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float line = ImGui::GetTextLineHeight(), right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
		ImDrawList* list = ImGui::GetWindowDrawList();
		// (its height is the one of the last time it was drawn)
		const ImVec2 from(at.x - 6.0f, at.y - 1.0f), to(right + 6.0f, at.y + msg.Height - m_Style.MessageSpacing + 1.0f);
		if (msg.Height > 0.0f) {
			ImVec4 tint = levelColor.ToImVec4();
			tint.w = 0.09f;
			if (wrong) list->AddRectFilled(from, to, ImGui::GetColorU32(tint));
			if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(from, to)) list->AddRectFilled(from, to, IM_COL32(255, 255, 255, 10));
		}
		ImGui::BeginGroup();
		char time[32];
		snprintf(time, sizeof(time), "%.2f", msg.Timestamp);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, timeWidth - ImGui::CalcTextSize(time).x));
		ImGui::PushStyleColor(ImGuiCol_Text, m_Style.TimestampColor.ToImVec4());
		ImGui::TextUnformatted(time);
		ImGui::PopStyleColor();
		ImGui::SameLine();
		const ImVec2 mark = ImGui::GetCursorScreenPos();
		const ImVec2 middle(mark.x + 4.0f, mark.y + line * 0.5f);
		const ImU32 color = ImGui::GetColorU32(levelColor.ToImVec4());
		if (kind == Warnings || msg.Level == LogLevel::ScriptWarning || msg.Level == LogLevel::CompileWarning)
			list->AddTriangleFilled(ImVec2(middle.x, middle.y - 4.5f), ImVec2(middle.x + 5.0f, middle.y + 4.0f), ImVec2(middle.x - 5.0f, middle.y + 4.0f), color);
		else if (wrong) list->AddRectFilled(ImVec2(middle.x - 4.0f, middle.y - 4.0f), ImVec2(middle.x + 4.0f, middle.y + 4.0f), color, 1.5f);
		else list->AddCircleFilled(middle, kind == Trace || kind == Info ? 1.8f : 3.0f, color);
		ImGui::Dummy(ImVec2(9.0f, line));
		ImGui::SameLine();
		if (msg.Repeats > 0) {
			ImGui::PushStyleColor(ImGuiCol_Text, m_Style.WarningColor.ToImVec4());
			ImGui::Text("x%d", msg.Repeats + 1);
			ImGui::PopStyleColor();
			ImGui::SameLine();
		}
		if (msg.Category != "Engine" && msg.Category != "General") {
			ImGui::PushStyleColor(ImGuiCol_Text, m_Style.CategoryColor.ToImVec4());
			ImGui::TextUnformatted(msg.Category.c_str());
			ImGui::PopStyleColor();
			ImGui::SameLine();
		}
		ImGui::PushStyleColor(ImGuiCol_Text, levelColor.ToImVec4());
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextUnformatted(msg.Message.c_str(), msg.Message.c_str() + msg.Message.size());
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
		ImGui::EndGroup();

		std::string file;
		int place = 0;
		if (ImGui::IsItemHovered()) {
			if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) ImGui::OpenPopup("line");
			if (OnOpenSource && SourceIn(msg.Message, file, place)) {
				ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) OnOpenSource(file, place);
			}
		}
		ImGui::PushFont(ImGuiLayer::Fonts().Regular, 0.0f);
		if (ContextMenu::Begin("line")) {
			if (OnOpenSource && SourceIn(msg.Message, file, place) && ContextMenu::Item("Open the File", Icon::File, "Double click")) OnOpenSource(file, place);
			if (ContextMenu::Item("Copy", Icon::Duplicate)) ImGui::SetClipboardText(msg.Message.c_str());
			if (ContextMenu::Item("Show Only Messages Like This", Icon::Search)) {
				const std::string start = msg.Message.substr(0, std::min<size_t>(msg.Message.find_first_of(":'\"0123456789"), 40));
				snprintf(m_Filters.SearchFilter, sizeof(m_Filters.SearchFilter), "%s", start.c_str());
			}
			if (ContextMenu::Item("Show Only What Comes From There", Icon::List)) m_Filters.CategoryFilter = msg.Category;
			ContextMenu::End();
		}
		ImGui::PopFont();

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

} // namespace Lunex::UI
