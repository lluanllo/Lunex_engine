#include "stpch.h"
#include "SurfaceField.h"

#include "Gameplay/Footsteps.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex::UI {

	bool SurfaceField(const char* id, std::string& surface, const char* none, float width) {
		bool changed = false;
		ImGui::SetNextItemWidth(width);
		if (!ImGui::BeginCombo(id, surface.empty() ? none : surface.c_str(), ImGuiComboFlags_HeightLargest)) return false;
		static char s_Other[48] = {};
		const auto& names = Footsteps::Surfaces();
		if (ImGui::IsWindowAppearing()) {
			const bool usual = std::find(names.begin(), names.end(), surface) != names.end();
			strncpy_s(s_Other, usual ? "" : surface.c_str(), sizeof(s_Other) - 1);
		}
		if (ImGui::Selectable(none, surface.empty())) { surface.clear(); changed = true; }
		for (const std::string& name : names)
			if (ImGui::Selectable(name.c_str(), name == surface)) { surface = name; changed = true; }
		ImGui::Separator();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::InputTextWithHint("##other", "another name", s_Other, sizeof(s_Other), ImGuiInputTextFlags_EnterReturnsTrue) && s_Other[0]) {
			surface = s_Other;
			changed = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndCombo();
		return changed;
	}

}
