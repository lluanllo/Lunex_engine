#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Icons/Icons.h"
#include "UI/Controls/PickerMenu.h"

#include "UI/LunexUI.h"
#include "UI/Controls/SurfaceField.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialOverridesUI.h"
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

// Material of a mesh: slots per submesh, new / duplicate, surface settings

namespace Lunex::Inspectors {

	void DrawMaterial(Entity entity, InspectorContext& context) {
		using namespace UI;

		ComponentDrawer::Draw<MaterialComponent>("Material", entity, [&](auto& component) {
			MeshComponent* mesh = entity.HasComponent<MeshComponent>() ? &entity.GetComponent<MeshComponent>() : nullptr;
			const bool isDefault = component.IsDefaultMaterial();
			const bool perSubmesh = mesh && mesh->HasPerSubmeshMaterials() && isDefault;

			// New material file next to the project's other materials, based on `source` (or empty)
			auto createMaterial = [&](const Ref<MaterialAsset>& source, const std::string& baseName) -> Ref<MaterialAsset> {
				std::filesystem::path folder;
				if (auto project = ProjectManager::GetActiveProject()) folder = project->GetAssetDirectory() / "Materials";
				if (folder.empty()) { LNX_LOG_WARN("Open a project to create materials"); return nullptr; }
				std::error_code ec;
				std::filesystem::create_directories(folder, ec);
				std::string safe;
				for (char c : baseName) safe += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ') ? c : '_';
				if (safe.empty()) safe = "Material";
				std::filesystem::path path = folder / (safe + ".lumat");
				for (int i = 1; std::filesystem::exists(path); i++) path = folder / (safe + "." + (i < 10 ? "00" : i < 100 ? "0" : "") + std::to_string(i) + ".lumat");
				Ref<MaterialAsset> material = source ? source->Clone() : MaterialRegistry::Get().CreateNewMaterial(path.stem().string());
				material->SetName(path.stem().string());
				material->EnsureNodeGraph();
				if (!material->SaveToFile(path)) return nullptr;
				return MaterialRegistry::Get().LoadMaterial(path);
			};

			// ---- Slots: one per imported submesh material, or the entity's material ----
			Ref<MaterialAsset> current;
			if (perSubmesh) {
				static std::unordered_map<uint64_t, int> s_Slots;
				int& slot = s_Slots[static_cast<uint64_t>(entity.GetUUID())];
				std::vector<Ref<MaterialAsset>> slots;
				for (uint32_t i = 0; i < mesh->MeshModel->GetMeshes().size(); i++) {
					Ref<MaterialAsset> m = mesh->GetSubmeshMaterial(i);
					if (m && std::find(slots.begin(), slots.end(), m) == slots.end()) slots.push_back(m);
				}
				slot = std::clamp(slot, 0, std::max(0, static_cast<int>(slots.size()) - 1));
				const float rows = std::clamp(static_cast<float>(slots.size()), 2.0f, 6.0f);
				if (ImGui::BeginListBox("##slots", ImVec2(-FLT_MIN, rows * ImGui::GetTextLineHeightWithSpacing() + 6.0f))) {
					for (int i = 0; i < static_cast<int>(slots.size()); i++) {
						ImGui::PushID(i);
						if (ImGui::Selectable(slots[i]->GetName().c_str(), slot == i)) slot = i;
						ImGui::PopID();
					}
					ImGui::EndListBox();
				}
				if (!slots.empty()) current = slots[slot];
			}
			else if (!isDefault && component.Instance) current = component.Instance->GetBaseAsset();

			// ---- Data block row: browse, name, new, single user copy, unlink, node editor ----
			const float h = ImGui::GetFrameHeight();
			if (ImGui::Button("v##browse", ImVec2(h, h))) ImGui::OpenPopup("##materials");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Browse materials");
			if (UI::PickerMenu::Begin("##materials")) {
				auto all = MaterialRegistry::Get().GetAllMaterials();
				std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a->GetName() < b->GetName(); });
				std::vector<UI::PickerItem> items;
				for (const auto& m : all) {
					if (!m || m == MaterialRegistry::Get().GetDefaultMaterial() || m->GetPath().empty()) continue;
					items.push_back({ "Materials", m->GetName(), m->GetPath().filename().string(), UI::Icon::AssetMaterial, IM_COL32(255, 150, 60, 255),
						[&component, m] { component.SetMaterialAsset(m); }, m == current ? "Current" : nullptr });
				}
				UI::PickerMenu::Draw("Material", "Which material?", items);
				UI::PickerMenu::End();
			}
			ImGui::SameLine(0.0f, 2.0f);
			if (current) {
				const float buttons = (h + 2.0f) * (perSubmesh ? 2.0f : 3.0f) + 62.0f;
				char name[128];
				strncpy_s(name, current->GetName().c_str(), sizeof(name) - 1);
				ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - buttons));
				if (ImGui::InputText("##matname", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue) && name[0]) {
					current->SetName(name);
					if (!current->GetPath().empty()) current->Save();
				}
				ImGui::SameLine(0.0f, 2.0f);
				if (ImGui::Button("2##copy", ImVec2(h, h))) {
					if (auto copy = createMaterial(current, current->GetName())) component.SetMaterialAsset(copy);
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Make a copy for this object (edits stop affecting the others)");
				ImGui::SameLine(0.0f, 2.0f);
				if (!perSubmesh) {
					if (UI::RemoveButton()) component.SetMaterialAsset(MaterialRegistry::Get().GetDefaultMaterial());
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Unlink the material");
					ImGui::SameLine(0.0f, 2.0f);
				}
				if (ImGui::Button("Nodes", ImVec2(60.0f, h)) && context.OnMaterialEdit) context.OnMaterialEdit(current);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open the node editor");
			}
			else if (ImGui::Button("+ New", ImVec2(-FLT_MIN, h))) {
				if (auto created = createMaterial(nullptr, entity.GetName())) component.SetMaterialAsset(created);
			}

			void* payloadData = nullptr;
			if (ComponentDrawer::AcceptDropPayload("CONTENT_BROWSER_ITEM", &payloadData)) {
				ContentBrowserPayload* data = (ContentBrowserPayload*)payloadData;
				if (std::string(data->Extension) == ".lumat") component.SetMaterialAsset(data->FilePath);
				else LNX_LOG_WARN("Only .lumat files are valid materials");
			}

			// ---- What it sounds like when stepped on ----
			if (current && !current->GetPath().empty()) {
				BeginPropertyRow("Sounds Like", "What it is made of, for the Footsteps of who walks on it. Saved in the material: every object with it sounds the same");
				std::string surface = current->GetSurface();
				if (SurfaceField("##surface", surface, "Not set", ImGui::GetContentRegionAvail().x)) {
					current->SetSurface(surface);
					current->Save();
				}
				EndPropertyRow();
			}

			// ---- What this object changes of it ----
			if (current && !perSubmesh && component.Instance) {
				const bool own = component.HasLocalOverrides();
				if (ImGui::CollapsingHeader(own ? "Only This Object (changed)###own" : "Only This Object###own", own ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
					UI::DrawMaterialOverrides(*component.Instance);
					if (component.HasLocalOverrides() && ImGui::Button("Back to the Material", ImVec2(-FLT_MIN, h))) component.ResetOverrides();
				}
			}

			// ---- Surface (Principled BSDF and whatever feeds it) ----
			if (current) {
				if (ImGui::CollapsingHeader("Surface", ImGuiTreeNodeFlags_DefaultOpen)) {
					UI::DrawMaterialSurface(current);
				}
			}
			else if (!perSubmesh) TextWrapped("Default material. Press New to give this object its own.", TextVariant::Muted);
		}, false); // Material cannot be removed independently
	}

}
