#include "stpch.h"
#include "VertexGroupField.h"

#include "UI/LunexUI.h"
#include "Scene/Components.h"
#include "Scene/Systems/HairSystem.h"

#include <imgui.h>

#include <algorithm>
#include <vector>

namespace Lunex::UI {

	Ref<Model> VertexGroupModel(Entity entity) {
		return HairSystem::SkinOf(entity);
	}

	bool VertexGroupField(const char* label, std::string& group, bool* invert, Entity of, const char* help) {
		std::vector<std::string> names{ "None" };
		if (of && of.HasComponent<SkinWeightsComponent>())
			for (const std::string& name : of.GetComponent<SkinWeightsComponent>().Weights.Groups) names.push_back(name);
		int index = 0;
		if (!group.empty()) {
			const auto found = std::find(names.begin() + 1, names.end(), group);
			index = static_cast<int>(found - names.begin());
			if (found == names.end()) names.push_back(group + " (missing)");
		}
		const int before = index;
		bool changed = false;
		ImGui::PushID(label);
		if (PropertyDropdown(label, index, names, help) && index != before && (index == 0 || names[static_cast<size_t>(index)] != group + " (missing)")) {
			group = index == 0 ? std::string() : names[static_cast<size_t>(index)];
			changed = true;
		}
		if (invert && !group.empty()) changed = PropertyCheckbox("Invert", *invert, "Uses 1 - weight") || changed;
		ImGui::PopID();
		return changed;
	}

}
