#include "stpch.h"
#define IMGUI_DEFINE_MATH_OPERATORS
#include "CodeEditor.h"

#include "ImGui/ImGuiLayer.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>

namespace Lunex::UI {

	namespace {
		ImU32 ColorOf(CodeWord kind) {
			switch (kind) {
				case CodeWord::Keyword:   return IM_COL32(198, 146, 233, 255);
				case CodeWord::Type:      return IM_COL32(97, 190, 214, 255);
				case CodeWord::Known:     return IM_COL32(229, 192, 123, 255);
				case CodeWord::Mine:      return IM_COL32(236, 148, 96, 255);
				case CodeWord::Number:    return IM_COL32(152, 205, 132, 255);
				case CodeWord::Comment:   return IM_COL32(116, 128, 122, 255);
				case CodeWord::Directive: return IM_COL32(150, 160, 190, 255);
				default:                  return IM_COL32(220, 223, 228, 255);
			}
		}
		bool IsWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
	}

	void CodeEditor::Read(const std::string& text) {
		m_Shown = text;
		m_Starts.assign(1, 0);
		m_Lines.assign(1, {});
		const int size = static_cast<int>(text.size());
		const auto add = [&](int from, int to, CodeWord kind) { if (to > from) m_Lines.back().push_back({ from, to, kind }); };
		bool comment = false;   // a /* that goes on
		int i = 0;
		while (i < size) {
			const char c = text[i];
			if (c == '\n') { m_Starts.push_back(++i); m_Lines.emplace_back(); continue; }
			const int from = i;
			const auto rest = [&] { while (i < size && text[i] != '\n') i++; };
			if (comment || (c == '/' && i + 1 < size && text[i + 1] == '*')) {
				if (!comment) i += 2;
				comment = true;
				while (i < size && text[i] != '\n') {
					if (text[i] == '*' && i + 1 < size && text[i + 1] == '/') { i += 2; comment = false; break; }
					i++;
				}
				add(from, i, CodeWord::Comment);
			}
			else if (c == '/' && i + 1 < size && text[i + 1] == '/') { rest(); add(from, i, CodeWord::Comment); }
			else if (c == '#') { rest(); add(from, i, CodeWord::Directive); }
			else if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && i + 1 < size && std::isdigit(static_cast<unsigned char>(text[i + 1])))) {
				while (i < size && (IsWord(text[i]) || text[i] == '.')) i++;
				add(from, i, CodeWord::Number);
			}
			else if (IsWord(c)) {
				while (i < size && IsWord(text[i])) i++;
				add(from, i, Kind ? Kind(text.substr(from, i - from)) : CodeWord::Plain);
			}
			else {
				while (i < size && text[i] != '\n' && text[i] != '/' && text[i] != '#' && text[i] != '.' && !IsWord(text[i])) i++;
				if (i == from) i++;
				add(from, i, CodeWord::Plain);
			}
		}
	}

	int CodeEditor::OnEdit(ImGuiInputTextCallbackData* data) {
		auto& self = *static_cast<CodeEditor*>(data->UserData);
		if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
			self.m_Text->resize(data->BufTextLen);
			data->Buf = self.m_Text->data();
			return 0;
		}
		if (self.m_Wanted >= 0) {
			data->CursorPos = data->SelectionStart = data->SelectionEnd = std::min(self.m_Wanted, data->BufTextLen);
			self.m_Wanted = -1;
		}
		// Enter keeps the indentation of the line above, one more after a brace; a closing brace goes back
		if (self.m_Length >= 0 && data->BufTextLen == self.m_Length + 1 && data->CursorPos > 0) {
			const char typed = data->Buf[data->CursorPos - 1];
			if (typed == '\n' && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
				const int end = data->CursorPos - 1;
				int start = end;
				while (start > 0 && data->Buf[start - 1] != '\n') start--;
				std::string indent;
				for (int i = start; i < end && (data->Buf[i] == '\t' || data->Buf[i] == ' '); i++) indent += data->Buf[i];
				int last = end - 1;
				while (last > start && (data->Buf[last] == ' ' || data->Buf[last] == '\t')) last--;
				if (last >= start && data->Buf[last] == '{') indent += '\t';
				if (!indent.empty()) data->InsertChars(data->CursorPos, indent.c_str());
			}
			else if (typed == '}') {
				int start = data->CursorPos - 1;
				while (start > 0 && data->Buf[start - 1] == '\t') start--;
				if (start < data->CursorPos - 1 && (start == 0 || data->Buf[start - 1] == '\n')) {
					int open = 1, i = start - 1;   // to where its own brace is
					while (i >= 0 && open > 0) { if (data->Buf[i] == '}') open++; else if (data->Buf[i] == '{') open--; i--; }
					int line = i + 1, tabs = 0;
					while (line > 0 && data->Buf[line - 1] != '\n') line--;
					while (data->Buf[line + tabs] == '\t') tabs++;
					const int extra = (data->CursorPos - 1 - start) - tabs;
					if (open == 0 && extra > 0) data->DeleteChars(start, extra);
				}
			}
		}
		self.m_Length = data->BufTextLen;
		self.m_Cursor = data->CursorPos;
		return 0;
	}

	bool CodeEditor::Draw(const char* id, std::string& text, std::span<const CodeMark> marks, ImVec2 size) {
		ImGui::PushFont(ImGuiLayer::Fonts().Mono, 0.0f);
		ImGui::PushID(id);
		if (text != m_Shown) Read(text);
		if (m_WantedLine > 0) {
			m_Wanted = m_Starts[std::min(m_WantedLine, static_cast<int>(m_Starts.size())) - 1];
			m_WantedLine = 0;
			m_Focus = true;
		}
		const float height = ImGui::GetFontSize(), digit = ImGui::CalcTextSize("0").x;
		const float gutter = digit * (std::max<int>(3, static_cast<int>(std::to_string(m_Starts.size()).size())) + 2.5f);
		const ImVec2 corner = ImGui::GetCursorScreenPos();
		if (size.x <= 0.0f) size.x = ImGui::GetContentRegionAvail().x + size.x;
		if (size.y <= 0.0f) size.y = ImGui::GetContentRegionAvail().y + size.y;
		size = ImMax(size, ImVec2(gutter + 60.0f, height * 3.0f));

		ImDrawList* outside = ImGui::GetWindowDrawList();
		outside->AddRectFilled(corner, corner + size, IM_COL32(24, 25, 28, 255), 4.0f);
		ImGui::SetCursorScreenPos(corner + ImVec2(gutter, 0.0f));
		ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));   // (its letters are drawn below, in colours)
		ImGui::PushStyleColor(ImGuiCol_InputTextCursor, IM_COL32(255, 255, 255, 255));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
		if (m_Focus) { ImGui::SetKeyboardFocusHere(); m_Focus = false; }
		if (ImGui::GetActiveID() != ImGui::GetID("##text")) m_Length = -1;
		if (m_Reload) {
			if (ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetID("##text"))) state->ReloadUserBufAndKeepSelection();
			m_Reload = false;
		}
		m_Text = &text;
		const bool changed = ImGui::InputTextMultiline("##text", text.data(), text.capacity() + 1, ImVec2(size.x - gutter, size.y), ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_CallbackResize, &CodeEditor::OnEdit, this);
		m_Text = nullptr;
		const bool typing = ImGui::IsItemActive();
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(3);
		if (text != m_Shown) Read(text);

		m_Cursor = std::clamp(m_Cursor, 0, static_cast<int>(text.size()));
		m_Line = static_cast<int>(std::upper_bound(m_Starts.begin(), m_Starts.end(), m_Cursor) - m_Starts.begin());
		m_Column = m_Cursor - m_Starts[m_Line - 1] + 1;

		// Over the window that the field scrolls in
		const ImGuiWindow* parent = ImGui::GetCurrentWindow();
		if (!parent->DC.ChildWindows.empty()) {
			ImGuiWindow* inside = parent->DC.ChildWindows.back();
			const ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetID("##text"));
			ImFont* font = ImGui::GetFont();
			ImVec2 origin = inside->DC.CursorStartPos + ImGui::GetStyle().FramePadding;
			const ImRect clip = inside->InnerRect;
			const float left = origin.x - (state && typing ? state->Scroll.x : 0.0f);
			const int first = std::max(0, static_cast<int>((clip.Min.y - origin.y) / height));
			const int last = std::min(static_cast<int>(m_Lines.size()) - 1, static_cast<int>((clip.Max.y - origin.y) / height));
			ImDrawList* list = inside->DrawList;
			list->PushClipRect(clip.Min, clip.Max, true);
			outside->PushClipRect(corner, corner + size, true);
			for (int n = first; n <= last; n++) {
				const float y = origin.y + n * height;
				const CodeMark* mark = nullptr;
				for (const CodeMark& m : marks) if (m.Line == n + 1) { mark = &m; break; }
				if (mark) list->AddRectFilled(ImVec2(clip.Min.x, y), ImVec2(clip.Max.x, y + height), IM_COL32(220, 60, 60, 38));
				else if (typing && n + 1 == m_Line) list->AddRectFilled(ImVec2(clip.Min.x, y), ImVec2(clip.Max.x, y + height), IM_COL32(255, 255, 255, 9));
				float x = left;
				for (const Token& t : m_Lines[n]) {
					const char* from = text.data() + t.Begin, *to = text.data() + t.End;
					const float width = font->CalcTextSizeA(height, FLT_MAX, 0.0f, from, to).x;
					if (x + width > clip.Min.x && x < clip.Max.x) list->AddText(font, height, ImVec2(x, y), ColorOf(t.Kind), from, to);
					x += width;
				}
				if (mark) list->AddText(font, height, ImVec2(x + digit * 3.0f, y), IM_COL32(255, 120, 110, 235), mark->Text.c_str());

				const std::string number = std::to_string(n + 1);
				const ImU32 color = mark ? IM_COL32(255, 110, 100, 255) : n + 1 == m_Line ? IM_COL32(200, 203, 210, 255) : IM_COL32(98, 102, 112, 255);
				outside->AddText(ImVec2(corner.x + gutter - digit * (number.size() + 1.0f), y), color, number.c_str());
				if (mark) {
					outside->AddCircleFilled(ImVec2(corner.x + digit * 0.8f, y + height * 0.5f), height * 0.22f, IM_COL32(235, 80, 70, 255));
					if (ImGui::IsMouseHoveringRect(ImVec2(corner.x, y), ImVec2(clip.Max.x, y + height)) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) ImGui::SetTooltip("%s", mark->Text.c_str());
				}
			}
			outside->PopClipRect();
			list->PopClipRect();
		}
		ImGui::PopID();
		ImGui::PopFont();
		return changed;
	}

	void CodeEditor::Insert(std::string& text, const std::string& what) {
		const size_t at = std::min(static_cast<size_t>(m_Cursor), text.size());
		text.insert(at, what);
		m_Wanted = static_cast<int>(at + what.size());
		m_Focus = true;
	}

}
