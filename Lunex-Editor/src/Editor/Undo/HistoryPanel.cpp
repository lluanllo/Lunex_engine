#include "stpch.h"
#include "HistoryPanel.h"

#include "UndoHistory.h"

#include <imgui.h>

namespace Lunex::HistoryPanel {

	void Draw(UndoHistory& history, bool* open) {
		if (!*open) return;
		ImGui::SetNextWindowSize(ImVec2(320.0f, 420.0f), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("History", open)) {
			ImGui::BeginDisabled(!history.CanUndo());
			if (ImGui::Button("Undo")) history.Undo();
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(!history.CanRedo());
			if (ImGui::Button("Redo")) history.Redo();
			ImGui::EndDisabled();
			ImGui::SameLine();
			const auto& entries = history.GetEntries();
			const size_t position = history.GetPosition();
			ImGui::TextDisabled("%d / %d", static_cast<int>(position), static_cast<int>(entries.size()));
			ImGui::Separator();
			if (ImGui::BeginChild("##entries")) {
				size_t jump = position;
				bool clicked = false;
				if (ImGui::Selectable("Start", position == 0)) { jump = 0; clicked = true; }
				for (size_t i = 0; i < entries.size(); i++) {
					ImGui::PushID(static_cast<int>(i));
					// Undone entries are dimmed
					if (i >= position) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
					if (ImGui::Selectable(entries[i].Name.c_str(), position == i + 1)) { jump = i + 1; clicked = true; }
					if (i >= position) ImGui::PopStyleColor();
					ImGui::PopID();
				}
				if (clicked) history.JumpTo(jump);
			}
			ImGui::EndChild();
		}
		ImGui::End();
	}

}
