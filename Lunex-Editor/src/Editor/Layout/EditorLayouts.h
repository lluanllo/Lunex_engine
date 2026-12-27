#pragma once

/**
 * @file EditorLayouts.h
 * @brief Where each window of the editor goes: the place a window takes the first time it opens,
 * the arrangements made here (View > Layout) and the ones the user keeps, one file each in the
 * user's folder (Lunex/Layouts). What the user moves by hand stays in imgui.ini, as always.
 */

#include <imgui.h>

#include <string>
#include <vector>

namespace Lunex::EditorLayouts {

	struct Builtin {
		const char* Name;
		const char* About;
	};
	const std::vector<Builtin>& GetBuiltins();

	// Before ImGui::Begin: a window never placed opens as a tab of its area, not loose over the others
	void Place(const char* window);

	// An open window whose tab another one covers comes to the front. False if there is none: it is closed, or in sight already
	bool BringForward(const char* window);

	// Asked for from the menus; done where Dear ImGui lets the tree of windows change
	void Use(const std::string& name);
	void DockLoose();                  // the windows that float, to their places. The rest stays as it is

	std::vector<std::string> GetSaved();
	bool Save(const std::string& name, std::string& error);
	void Remove(const std::string& name);

	void LoadPending();                // out of the frame of Dear ImGui
	void BuildPending(ImGuiID dockSpace, const ImVec2& size);   // before the dock space is drawn

}
