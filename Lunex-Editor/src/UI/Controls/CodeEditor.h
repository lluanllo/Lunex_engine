#pragma once

/**
 * @file CodeEditor.h
 * @brief A text field for code: line numbers, colours, the lines that are wrong with what is wrong in them, tabs and
 * indentation. What the words are is told by who uses it.
 */

#include <imgui.h>

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace Lunex::UI {

	enum class CodeWord : uint8_t { Plain = 0, Keyword, Type, Known, Mine, Number, Comment, Directive };

	struct CodeMark { int Line = 0; std::string Text; };   // Line: from 1

	class CodeEditor {
	public:
		// What a word is; Plain for those it does not know
		std::function<CodeWord(const std::string&)> Kind;

		// True when the text has changed
		bool Draw(const char* id, std::string& text, std::span<const CodeMark> marks, ImVec2 size);

		void GoTo(int line) { m_WantedLine = line; }              // and take the keyboard
		void Replaced() { m_Reload = true; }                      // the text is another one: what the field holds of it is old
		void Insert(std::string& text, const std::string& what);  // where the cursor was
		void Recolor() { m_Shown.clear(); }                       // the words mean something else
		int Line() const { return m_Line; }
		int Column() const { return m_Column; }

	private:
		struct Token { int Begin, End; CodeWord Kind; };
		void Read(const std::string& text);
		static int OnEdit(ImGuiInputTextCallbackData* data);

		std::string m_Shown = "\x01";                 // the text of m_Lines
		std::vector<int> m_Starts;                    // of each line
		std::vector<std::vector<Token>> m_Lines;
		int m_Cursor = 0, m_Line = 1, m_Column = 1, m_Length = -1;
		int m_Wanted = -1;                            // where the cursor has to go
		int m_WantedLine = 0;
		bool m_Focus = false, m_Reload = false;
		std::string* m_Text = nullptr;                // while it is drawn
	};

}
