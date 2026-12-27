#include "stpch.h"
#include "HistoryPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "UndoHistory.h"
#include "UI/Controls/EmptyState.h"
#include "UI/UICore.h"

#include <imgui.h>

#include <optional>

namespace Lunex::HistoryPanel {

	void Draw(UndoHistory& history, bool* open) {
		if (!*open) return;
		ImGui::SetNextWindowSize(ImVec2(320.0f, 420.0f), ImGuiCond_FirstUseEver);
		EditorLayouts::Place("History");
		if (ImGui::Begin("History", open)) {
			const auto& entries = history.GetEntries();
			const size_t position = history.GetPosition();
			if (UI::IconButton("##undo", UI::Icon::Undo, { .Enabled = history.CanUndo(), .Tooltip = "Undo" })) history.Undo();
			ImGui::SameLine(0.0f, 4.0f);
			if (UI::IconButton("##redo", UI::Icon::Redo, { .Enabled = history.CanRedo(), .Tooltip = "Redo" })) history.Redo();
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			if (position == entries.size()) ImGui::TextDisabled(entries.size() == 1 ? "1 change" : "%zu changes", entries.size());
			else ImGui::TextDisabled("%zu of %zu changes, the rest can be redone", position, entries.size());
			ImGui::Separator();

			if (entries.empty()) UI::EmptyState(UI::Icon::History, "Nothing has changed yet", "Every change shows here, to go back to any of them");
			else if (ImGui::BeginChild("##entries")) {
				int* const shown = ImGui::GetStateStorage()->GetIntRef(ImGui::GetID("shown"), -1);   // (scrolls only when the place changes)
				const bool moved = *shown != static_cast<int>(position);
				*shown = static_cast<int>(position);
				std::optional<size_t> jump;
				const float height = ImGui::GetTextLineHeight() + 8.0f;
				ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 0.0f));
				ImDrawList* const dl = ImGui::GetWindowDrawList();
				for (size_t i = 0; i <= entries.size(); i++) {
					ImGui::PushID(static_cast<int>(i));
					const bool here = i == position, undone = i > position;
					const ImVec2 at = ImGui::GetCursorScreenPos();
					if (ImGui::Selectable("##entry", here, 0, ImVec2(0.0f, height))) jump = i;
					// A line through all of them, with a point for each: filled until where the scene is
					const float x = at.x + 12.0f, y = at.y + height * 0.5f;
					const ImU32 done = ImGui::GetColorU32(UI::Colors::Primary().ToImVec4()), rest = ImGui::GetColorU32(UI::Colors::BorderLight().ToImVec4());
					if (i > 0) dl->AddLine(ImVec2(x, at.y), ImVec2(x, y), undone ? rest : done, 1.5f);
					if (i < entries.size()) dl->AddLine(ImVec2(x, y), ImVec2(x, at.y + height), i >= position ? rest : done, 1.5f);
					dl->AddCircleFilled(ImVec2(x, y), here ? 5.0f : 3.0f, undone ? rest : done);
					dl->AddText(ImVec2(at.x + 28.0f, at.y + 4.0f), ImGui::GetColorU32(undone ? ImGuiCol_TextDisabled : ImGuiCol_Text), i == 0 ? "As it was opened" : entries[i - 1].Name.c_str());
					if (here && moved) ImGui::SetScrollHereY();
					ImGui::PopID();
				}
				ImGui::PopStyleVar();
				if (jump) history.JumpTo(*jump);
			}
			if (!entries.empty()) ImGui::EndChild();
		}
		ImGui::End();
	}

}
