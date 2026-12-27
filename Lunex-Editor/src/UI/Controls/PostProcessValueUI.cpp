#include "stpch.h"
#include "PostProcessValueUI.h"

#include "Renderer/PostProcess/PostProcessZones.h"
#include "UI/Controls/ValueSlider.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

namespace Lunex::UI {

	bool PostProcessValue(const PostProcessField& f, glm::vec3& value) {
		ImGui::SetNextItemWidth(-FLT_MIN);
		switch (f.Kind) {
			case PostProcessField::Type::Color:
				return ImGui::ColorEdit3("##value", glm::value_ptr(value), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_PickerHueWheel);
			case PostProcessField::Type::Switch: {
				bool on = value.x > 0.5f;
				if (!Checkbox("##value", &on)) return false;
				value = glm::vec3(on ? 1.0f : 0.0f);
				return true;
			}
			case PostProcessField::Type::ToneMapper: {
				int which = static_cast<int>(value.x + 0.5f);
				if (!ImGui::Combo("##value", &which, "ACES Film\0Reinhard\0Uncharted 2\0None (Linear)\0")) return false;
				value = glm::vec3(static_cast<float>(which));
				return true;
			}
			default: {
				float number = value.x;
				if (!SliderFloat("##value", &number, f.Min, f.Max, f.Format)) return false;
				value = glm::vec3(number);
				return true;
			}
		}
	}

}
