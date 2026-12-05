#include "stpch.h"
#include "UndoShortcuts.h"

#include "UndoHistory.h"
#include "Editor/Scene/SceneSession.h"

#include <imgui.h>

namespace Lunex::UndoShortcuts {

	namespace {
		// A button or key released, or the wheel turned: the user did something this frame
		bool UserActivity() {
			for (int button = 0; button < ImGuiMouseButton_COUNT; button++)
				if (ImGui::IsMouseReleased(button)) return true;
			for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++)
				if (ImGui::IsKeyReleased(static_cast<ImGuiKey>(key))) return true;
			return ImGui::GetIO().MouseWheel != 0.0f;
		}

		bool AnyMouseButtonDown() {
			for (int button = 0; button < ImGuiMouseButton_COUNT; button++)
				if (ImGui::IsMouseDown(button)) return true;
			return false;
		}
	}

	void Update(const SceneSession& scenes, bool toolActive, bool* showHistory) {
		UndoHistory& history = UndoHistory::Get();
		if (scenes.IsEditing() && scenes.Edited()) {
			if (UserActivity()) history.MarkActivity();
			const bool idle = !AnyMouseButtonDown() && !ImGui::IsAnyItemActive() && !toolActive && !ImGui::GetDragDropPayload();
			history.Update(scenes.Edited(), idle);

			const ImGuiIO& io = ImGui::GetIO();
			if (!io.WantTextInput && io.KeyCtrl && idle) {
				if (ImGui::IsKeyPressed(ImGuiKey_Z, true)) { if (io.KeyShift) history.Redo(); else history.Undo(); }
				else if (ImGui::IsKeyPressed(ImGuiKey_Y, true)) history.Redo();
			}
		}
		history.DrawPanel(showHistory);
	}

}
