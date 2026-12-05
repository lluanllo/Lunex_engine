#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Blueprint: asset slot, create / open in the editor

namespace Lunex::Inspectors {

	void DrawBlueprint(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<BlueprintComponent>("Blueprint", entity, [entity](auto& component) mutable {
			ComponentDrawer::BeginIndent();
			{
				auto resolve = [](const std::string& stored) {
					std::filesystem::path p(stored);
					if (p.is_relative() && Project::GetActive()) p = Project::GetActiveAssetDirectory() / p;
					return p;
				};
				if (component.BlueprintPath.empty()) {
					TextWrapped("Script this entity with nodes (events, flow, transform, physics, materials, particles...).", TextVariant::Muted);
					if (ButtonBlock("Create Blueprint", ButtonVariant::Primary)) {
						std::filesystem::path path = BlueprintEditorPanel::CreateForEntity(entity.GetComponent<TagComponent>().Tag);
						std::filesystem::path stored = path;
						if (Project::GetActive()) {
							std::error_code ec;
							auto rel = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
							if (!ec && !rel.empty()) stored = rel;
						}
						component.BlueprintPath = stored.generic_string();
						if (auto* editor = BlueprintEditorPanel::Get()) editor->Open(path);
					}
				}
				else {
					TextStyled(std::filesystem::path(component.BlueprintPath).filename().string(), TextVariant::Primary);
					if (ButtonBlock("Edit Blueprint", ButtonVariant::Primary)) {
						if (auto* editor = BlueprintEditorPanel::Get()) editor->Open(resolve(component.BlueprintPath));
					}
					if (Button("Remove Blueprint", ButtonVariant::Default, ButtonSize::Small)) component.BlueprintPath.clear();

					// Exposed variables
					if (auto asset = component.BlueprintPath.empty() ? nullptr : Blueprint::BlueprintAsset::GetOrLoad(resolve(component.BlueprintPath))) {
						bool header = false;
						for (const auto& v : asset->Variables) {
							if (!v.Exposed) continue;
							if (!header) { ComponentDrawer::DrawSectionHeader("", "Variables"); header = true; }
							auto it = component.Values.find(v.Name);
							std::string text = it != component.Values.end() ? it->second : v.Default;
							BeginPropertyRow(v.Name, it != component.Values.end() ? "Changed on this entity (right-click to reset)" : nullptr);
							ImGui::SetNextItemWidth(-FLT_MIN);
							if (VariableField(("##" + v.Name).c_str(), v.Type, text)) component.Values[v.Name] = text;
							if (it != component.Values.end() && ImGui::BeginPopupContextItem(("##reset" + v.Name).c_str())) {
								if (ImGui::MenuItem("Reset to the blueprint value")) component.Values.erase(v.Name);
								ImGui::EndPopup();
							}
							EndPropertyRow();
						}
					}
				}
				// Drop an existing .lublueprint from the Content Browser
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
						auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
						if (std::string(data->Extension) == ".lublueprint") {
							std::filesystem::path p(data->FilePath);
							if (Project::GetActive()) {
								std::error_code ec;
								auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
								if (!ec && !rel.empty()) p = rel;
							}
							component.BlueprintPath = p.generic_string();
						}
					}
					ImGui::EndDragDropTarget();
				}
			}
			ComponentDrawer::EndIndent();

		});
	}

}
