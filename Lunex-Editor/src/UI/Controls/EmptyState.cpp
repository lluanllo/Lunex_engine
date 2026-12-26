#include "stpch.h"
#include "EmptyState.h"

#include "UI/Controls/UIButton.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex::UI {

	namespace {
		// The text in lines of at most `width`, each in the middle; how high it is (drawn only when `dl`)
		float Centered(ImDrawList* dl, const char* text, ImVec2 at, float width, ImU32 color) {
			ImFont* const font = ImGui::GetFont();
			const float size = ImGui::GetFontSize(), height = ImGui::GetTextLineHeightWithSpacing(), wrap = std::max(std::min(width, 460.0f), 40.0f), top = at.y;
			for (const char* line = text, *end = text + strlen(text); line < end;) {
				const char* const paragraph = std::find(line, end, '\n');
				const char* cut = std::min(font->CalcWordWrapPosition(size, line, paragraph, wrap), paragraph);
				if (cut == line && line < paragraph) cut = line + 1;   // (not even a letter fits)
				if (dl) dl->AddText(ImVec2(at.x + (width - ImGui::CalcTextSize(line, cut).x) * 0.5f, at.y), color, line, cut);
				at.y += height;
				for (line = cut; line < paragraph && *line == ' ';) line++;
				if (line == paragraph) line++;
			}
			return at.y - top;
		}
	}

	bool EmptyState(Icon icon, const char* title, const char* help, const char* action) {
		const ImVec2 room = ImGui::GetContentRegionAvail(), start = ImGui::GetCursorScreenPos();
		const float lines = Centered(nullptr, title, start, room.x, 0) + Centered(nullptr, help, start, room.x, 0);
		const float button = action ? ImGui::GetFrameHeight() + 10.0f : 0.0f;
		// (the picture is the first thing to go in a low panel)
		const float picture = std::min(40.0f, room.y - lines - button - 12.0f);
		const bool pictured = picture >= 16.0f;
		const float height = lines + button + (pictured ? picture + 8.0f : 0.0f);
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		ImVec2 at(start.x, start.y + std::max((room.y - height) * 0.42f, 0.0f));
		if (pictured) {
			DrawIcon(dl, icon, ImVec2(at.x + (room.x - picture) * 0.5f, at.y), picture, ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.6f));
			at.y += picture + 8.0f;
		}
		at.y += Centered(dl, title, at, room.x, ImGui::GetColorU32(ImGuiCol_Text, 0.85f));
		at.y += Centered(dl, help, at, room.x, ImGui::GetColorU32(ImGuiCol_TextDisabled));
		bool pressed = false;
		if (action) {
			const float width = ImGui::CalcTextSize(action).x + 28.0f;
			ImGui::SetCursorScreenPos(ImVec2(at.x + (room.x - width) * 0.5f, at.y + 6.0f));
			pressed = Button(action, ButtonVariant::Primary, ButtonSize::Medium, Size(width, 0.0f));
		}
		else {
			ImGui::SetCursorScreenPos(start);
			ImGui::Dummy(ImVec2(room.x, std::max(at.y - start.y, 1.0f)));
		}
		return pressed;
	}

}
