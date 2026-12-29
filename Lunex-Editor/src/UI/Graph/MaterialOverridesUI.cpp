#include "stpch.h"
#include "MaterialOverridesUI.h"
#include "UI/Icons/Icons.h"

#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Resources/Render/MaterialInstance.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/LunexUI.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <vector>

namespace Lunex::UI {

	namespace {
		struct Parameter {
			std::string Name;
			glm::vec4 Value{ 0.0f };         // of the material
			glm::vec2 Range{ 0.0f };         // (0, 0): free
			Graph::PinType Type = Graph::PinType::Float;
			bool Exposed = false;            // a node with a name: whoever made the material meant it to be changed
		};

		std::vector<Parameter> ParametersOf(const MaterialAsset& material) {
			std::vector<Parameter> all;
			const auto graph = material.GetNodeGraph();
			const MaterialGraph::GraphRuntime* runtime = material.GetGraphRuntime();
			if (!graph || !runtime) return all;
			const MaterialGraph::CompiledGraph& compiled = runtime->GetCompiled();
			for (const auto& [name, slot] : compiled.NamedParams) {
				if (slot < 1 || slot > static_cast<int>(compiled.Params.size())) continue;   // (slot 0 is the time)
				const MaterialGraph::ParamRef& ref = compiled.Params[slot - 1];
				const Graph::Node* node = graph->FindNode(ref.Node);
				if (!node) continue;
				Parameter p{ name, MaterialGraph::EvaluateParam(*graph, ref) };
				if (ref.Pin == 0) {
					p.Exposed = true;
					if (!node->Outputs.empty()) p.Type = node->Outputs[0].Type;
				}
				else for (const Graph::Pin& pin : node->Inputs) if (pin.PinID == ref.Pin) { p.Type = pin.Type; p.Range = pin.Range; }
				all.push_back(std::move(p));
			}
			std::sort(all.begin(), all.end(), [](const Parameter& a, const Parameter& b) { return a.Exposed != b.Exposed ? a.Exposed : a.Name < b.Name; });
			return all;
		}

		std::string Text(const Parameter& p) {
			char text[64];
			if (p.Type == Graph::PinType::Color || p.Type == Graph::PinType::Vec3) snprintf(text, sizeof(text), "%.2f, %.2f, %.2f", p.Value.x, p.Value.y, p.Value.z);
			else snprintf(text, sizeof(text), "%.3g", p.Value.x);
			return text;
		}

		bool Field(const Parameter& p, glm::vec4& value) {
			switch (p.Type) {
				case Graph::PinType::Color: return ImGui::ColorEdit4("##value", glm::value_ptr(value), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_PickerHueWheel);
				case Graph::PinType::Vec3:  return ImGui::DragFloat3("##value", glm::value_ptr(value), 0.01f);
				case Graph::PinType::Vec2:  return ImGui::DragFloat2("##value", glm::value_ptr(value), 0.01f);
				default: break;
			}
			const bool changed = p.Range.y > p.Range.x ? ImGui::SliderFloat("##value", &value.x, p.Range.x, p.Range.y, "%.3f") : ImGui::DragFloat("##value", &value.x, 0.01f, 0.0f, 0.0f, "%.3f");
			if (changed) value = glm::vec4(value.x);
			return changed;
		}
	}

	bool DrawMaterialOverrides(MaterialInstance& instance) {
		const Ref<MaterialAsset> material = instance.GetBaseAsset();
		if (!material) return false;
		const std::vector<Parameter> all = ParametersOf(*material);
		bool changed = false, any = false;
		const float h = ImGui::GetFrameHeight();

		std::vector<PickerItem> others;
		for (const Parameter& p : all) {
			glm::vec4 value = p.Value;
			const bool own = instance.GetGraphParameter(p.Name, value);
			if (!own && !p.Exposed) {
				others.push_back({ "Surface", p.Name, "The material has " + Text(p), Icon::AssetMaterial, IM_COL32(255, 150, 60, 255),
					[&instance, &changed, p] { instance.SetGraphParameter(p.Name, p.Value); changed = true; } });
				continue;
			}
			any = true;
			ImGui::PushID(p.Name.c_str());
			BeginPropertyRow(p.Name, own ? "Of this object only" : "Of the material. Change it here and only this object changes");
			ImGui::BeginDisabled(!own);
			// (the button keeps its place, so that the fields are in line)
			if (UI::RemoveButton()) { instance.ClearGraphParameter(p.Name); changed = true; }
			ImGui::EndDisabled();
			if (own && ImGui::IsItemHovered()) ImGui::SetTooltip("Back to the value of the material");
			ImGui::SameLine(0.0f, 4.0f);
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (!own) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.6f);
			if (Field(p, value)) { instance.SetGraphParameter(p.Name, value); changed = true; }
			if (!own) ImGui::PopStyleVar();
			EndPropertyRow();
			ImGui::PopID();
		}
		if (!any) TextWrapped("This object looks like its material. Change a value here and the others with the same material stay as they are.", TextVariant::Muted);

		ImGui::BeginDisabled(others.empty());
		if (ImGui::Button("+ Change a Value", ImVec2(-FLT_MIN, h))) ImGui::OpenPopup("##ownvalues");
		ImGui::EndDisabled();
		if (PickerMenu::Begin("##ownvalues")) {
			PickerMenu::Draw("MaterialOwnValue", "Which value?", others);
			PickerMenu::End();
		}
		return changed;
	}

}
