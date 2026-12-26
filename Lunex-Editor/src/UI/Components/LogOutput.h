/**
 * @file LogOutput.h
 * @brief Console log output component for displaying messages
 * 
 * Used by ConsolePanel to render log messages with filtering,
 * colors, and scrolling behavior.
 */

#pragma once

#include "../UICore.h"
#include <vector>
#include <string>
#include <mutex>
#include <filesystem>
#include <functional>

namespace Lunex::UI {

	// ============================================================================
	// LOG LEVEL ENUM
	// ============================================================================
	
	enum class LogLevel {
		Trace = 0,
		Info,
		Warning,
		Error,
		Critical,
		
		// Script-specific levels
		ScriptInfo,
		ScriptWarning,
		ScriptError,
		
		// Compilation levels
		CompileStart,
		CompileSuccess,
		CompileError,
		CompileWarning
	};
	
	// ============================================================================
	// LOG MESSAGE STRUCTURE
	// ============================================================================
	
	struct LogMessage {
		float Height = 0.0f;   // it took on screen the last time (0: not drawn yet)
		std::string Message;
		std::string Category;
		LogLevel Level;
		float Timestamp;
		int Repeats = 0;       // more times it came in a row
		
		LogMessage() = default;
		LogMessage(const std::string& msg, LogLevel level, const std::string& category = "General")
			: Message(msg), Level(level), Category(category), Timestamp(0.0f) {}
	};
	
	// ============================================================================
	// LOG OUTPUT STYLE
	// ============================================================================
	
	struct LogOutputStyle {
		// Background colors
		Color Background = Colors::BgDark();
		Color FilterBarBg = Color::FromHex(0x1C1C1C);
		
		// Text colors by level
		Color TraceColor = Color(0.45f, 0.45f, 0.45f, 1.0f);
		Color InfoColor = Color(0.82f, 0.82f, 0.84f, 1.0f);
		Color WarningColor = Color(0.94f, 0.76f, 0.20f, 1.0f);
		Color ErrorColor = Color(0.93f, 0.33f, 0.31f, 1.0f);
		Color CriticalColor = Color(1.0f, 0.15f, 0.15f, 1.0f);
		
		// Script colors
		Color ScriptInfoColor = Color(0.35f, 0.75f, 0.95f, 1.0f);
		Color ScriptWarningColor = Color(0.94f, 0.76f, 0.25f, 1.0f);
		Color ScriptErrorColor = Color(0.95f, 0.35f, 0.35f, 1.0f);
		
		// Compilation colors
		Color CompileStartColor = Color(0.45f, 0.65f, 0.95f, 1.0f);
		Color CompileSuccessColor = Color(0.30f, 0.69f, 0.31f, 1.0f);
		Color CompileErrorColor = Color(0.93f, 0.33f, 0.33f, 1.0f);
		Color CompileWarningColor = Color(1.0f, 0.65f, 0.0f, 1.0f);
		
		// UI colors
		Color TimestampColor = Color(0.42f, 0.42f, 0.43f, 1.0f);
		Color CategoryColor = Color(0.35f, 0.60f, 0.80f, 1.0f);
		
		// Sizing
		float MessageSpacing = 3.0f;
	};
	
	// ============================================================================
	// LOG OUTPUT FILTERS
	// ============================================================================
	
	struct LogOutputFilters {
		bool ShowTrace = false;   // (hundreds of lines per scene: only when looked for)
		bool ShowInfo = true;
		bool ShowWarning = true;
		bool ShowError = true;   // and critical
		bool ShowScriptMessages = true;
		bool ShowCompileMessages = true;
		
		char SearchFilter[256] = "";
		std::string CategoryFilter = "All";
		
		bool AutoScroll = true;
	};
	
	// ============================================================================
	// LOG OUTPUT COMPONENT
	// ============================================================================
	
	class LogOutput {
	public:
		LogOutput();
		~LogOutput() = default;
		
		// Add messages (thread-safe)
		void AddMessage(const LogMessage& message);
		void AddMessage(const std::string& message, LogLevel level, const std::string& category = "General");
		
		// The messages the filters let through, as text (-1: the file cannot be written; else how many)
		int Save(const std::filesystem::path& path) const;

		// Clear all messages
		void Clear();
		
		// Rendering
		// actions: buttons of the owner at the right of the search, actionsWidth pixels of them
		void RenderFilterBar(const std::function<void()>& actions = {}, float actionsWidth = 0.0f);
		void RenderMessages();
		void DrawMenuItems();   // of its options, in a ContextMenu

		// A double click on a line that names a place in a file ("name.cpp(12): ...")
		static inline std::function<void(const std::string& file, int line)> OnOpenSource;
		
		// Access
		LogOutputStyle& GetStyle() { return m_Style; }
		const LogOutputStyle& GetStyle() const { return m_Style; }
		
		LogOutputFilters& GetFilters() { return m_Filters; }
		const LogOutputFilters& GetFilters() const { return m_Filters; }
		
		size_t GetMessageCount() const { return m_Messages.size(); }
		
		// Categories management
		void AddCategory(const std::string& category);
		const std::vector<std::string>& GetCategories() const { return m_Categories; }
		
	private:
		// Kinds of message with a switch of their own in the bar
		enum Kind { Trace = 0, Info, Warnings, Errors, Script, Compile, KindCount };
		static Kind KindOf(LogLevel level);
		bool& Shown(int kind);
		void DrawLogMessage(const LogMessage& msg, int index, float timeWidth);
		std::string Shown() const;   // the lines the filters let through, as text
		bool PassesFilters(const LogMessage& msg) const;
		Color GetLogLevelColor(LogLevel level) const;
		const char* GetLogLevelIcon(LogLevel level) const;
		
	private:
		std::vector<LogMessage> m_Messages;
		std::vector<std::string> m_Categories;
		
		LogOutputStyle m_Style;
		LogOutputFilters m_Filters;
		
		int m_Counts[KindCount] = {};
		bool m_ScrollToBottom = false;
		mutable std::mutex m_Mutex;
		
		static constexpr size_t MAX_MESSAGES = 10000;
		float m_DrawnWidth = 0.0f;
	};
	
	// ============================================================================
	// HELPER FUNCTIONS FOR LOG LEVEL
	// ============================================================================
	
	inline bool IsScriptLevel(LogLevel level) {
		return level == LogLevel::ScriptInfo || 
			   level == LogLevel::ScriptWarning || 
			   level == LogLevel::ScriptError;
	}
	
	inline bool IsCompileLevel(LogLevel level) {
		return level == LogLevel::CompileStart || 
			   level == LogLevel::CompileSuccess || 
			   level == LogLevel::CompileError ||
			   level == LogLevel::CompileWarning;
	}

} // namespace Lunex::UI
