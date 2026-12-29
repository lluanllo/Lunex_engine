#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/AssetFileOperations.h"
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

// C++ script: build state, public variables (edit and play mode)

namespace Lunex::Inspectors {

	namespace {

		// Edit-mode field: value = inspector override, or the default parsed from the source
		bool DrawScriptField(const ScriptFieldInfo& field, std::unordered_map<std::string, ScriptFieldValue>& overrides) {
			using namespace UI;
			auto it = overrides.find(field.Name);
			const bool overridden = (it != overrides.end() && it->second.Type == field.Default.Type);
			ScriptFieldValue value = overridden ? it->second : field.Default;
			bool changed = false;
			const char* tip = field.Tooltip.empty() ? nullptr : field.Tooltip.c_str();

			ImGui::PushID(field.Name.c_str());
			switch (field.Default.Type) {
				case ScriptFieldType::Float:
					changed = field.HasRange
						? PropertySlider(field.Name, value.Number.x, field.Min, field.Max, "%.3f", tip)
						: PropertyFloat(field.Name, value.Number.x, 0.05f, 0.0f, 0.0f, tip);
					break;
				case ScriptFieldType::Int: {
					int v = static_cast<int>(value.Number.x);
					BeginPropertyRow(field.Name, tip);
					ImGui::SetNextItemWidth(-1);
					if (ImGui::DragInt("##int", &v)) { value.Number.x = static_cast<float>(v); changed = true; }
					EndPropertyRow();
					break;
				}
				case ScriptFieldType::Bool: {
					bool b = value.Number.x != 0.0f;
					if (PropertyCheckbox(field.Name, b, tip)) { value.Number.x = b ? 1.0f : 0.0f; changed = true; }
					break;
				}
				case ScriptFieldType::Vec2: {
					glm::vec2 v(value.Number.x, value.Number.y);
					if (PropertyVec2(field.Name, v, 0.05f, tip)) { value.Number.x = v.x; value.Number.y = v.y; changed = true; }
					break;
				}
				case ScriptFieldType::Vec3: {
					glm::vec3 v(value.Number);
					if (PropertyVec3(field.Name, v, 0.05f, tip)) { value.Number = glm::vec4(v, 0.0f); changed = true; }
					break;
				}
				case ScriptFieldType::String: {
					char buf[512];
					strncpy_s(buf, value.String.c_str(), _TRUNCATE);
					BeginPropertyRow(field.Name, tip);
					ImGui::SetNextItemWidth(-1);
					if (ImGui::InputText("##str", buf, sizeof(buf))) { value.String = buf; changed = true; }
					EndPropertyRow();
					break;
				}
			}

			// Overridden values are marked and can be reset to the script's default
			if (overridden) {
				if (UI::ContextMenu::BeginForLastItem("##fieldctx")) {
					if (UI::ContextMenu::Item("Reset to script default", UI::Icon::Undo)) { overrides.erase(field.Name); UI::ContextMenu::End(); ImGui::PopID(); return true; }
					UI::ContextMenu::End();
				}
			}
			ImGui::PopID();

			if (changed) overrides[field.Name] = value;
			return changed;
		}

		// Play-mode field: edits the live variable inside the running script
		void DrawLiveScriptVariable(const VarMetadata& var) {
			using namespace UI;
			if (!var.DataPtr) return;
			const char* tip = var.Tooltip.empty() ? nullptr : var.Tooltip.c_str();
			ImGui::PushID(var.Name.c_str());
			switch (var.Type) {
				case VarType::Float: {
					float& f = *static_cast<float*>(var.DataPtr);
					if (var.HasRange) PropertySlider(var.Name, f, var.MinValue, var.MaxValue, "%.3f", tip);
					else PropertyFloat(var.Name, f, 0.05f, 0.0f, 0.0f, tip);
					break;
				}
				case VarType::Int: {
					BeginPropertyRow(var.Name, tip);
					ImGui::SetNextItemWidth(-1);
					ImGui::DragInt("##int", static_cast<int*>(var.DataPtr));
					EndPropertyRow();
					break;
				}
				case VarType::Bool: PropertyCheckbox(var.Name, *static_cast<bool*>(var.DataPtr), tip); break;
				case VarType::Vec2: {
					auto* v = static_cast<Lunex::Vec2*>(var.DataPtr);
					glm::vec2 g(v->x, v->y);
					if (PropertyVec2(var.Name, g, 0.05f, tip)) { v->x = g.x; v->y = g.y; }
					break;
				}
				case VarType::Vec3: {
					auto* v = static_cast<Lunex::Vec3*>(var.DataPtr);
					glm::vec3 g(v->x, v->y, v->z);
					if (PropertyVec3(var.Name, g, 0.05f, tip)) { v->x = g.x; v->y = g.y; v->z = g.z; }
					break;
				}
				case VarType::String: {
					auto* s = static_cast<std::string*>(var.DataPtr);
					char buf[512];
					strncpy_s(buf, s->c_str(), _TRUNCATE);
					BeginPropertyRow(var.Name, tip);
					ImGui::SetNextItemWidth(-1);
					if (ImGui::InputText("##str", buf, sizeof(buf))) *s = buf;
					EndPropertyRow();
					break;
				}
			}
			ImGui::PopID();
		}
	}

	namespace {
		// The project's C++ scripts. Plugins are built on their own, and build folders hold no scripts
		std::vector<std::string> ProjectScripts() {
			namespace fs = std::filesystem;
			std::vector<std::string> scripts;
			if (!Project::GetActive()) return scripts;
			std::error_code ec;
			fs::recursive_directory_iterator it(Project::GetActiveAssetDirectory(), fs::directory_options::skip_permission_denied, ec), end;
			for (; !ec && it != end; it.increment(ec)) {
				std::error_code entryError;
				if (it->is_directory(entryError)) {
					const std::string folder = it->path().filename().string();
					if (folder == "bin" || folder == "bin-int" || folder == "Plugins") it.disable_recursion_pending();
				}
				else if (it->path().extension() == ".cpp") scripts.push_back(Project::StoredAssetPath(it->path()));
			}
			std::sort(scripts.begin(), scripts.end());
			return scripts;
		}

		void AddScriptTo(ScriptComponent& component, const std::string& script) {
			component.AddScript(script);
			LNX_LOG_INFO("Added script: {0}", script);
		}

		void DrawAddScriptPopup(ScriptComponent& component) {
			static std::vector<std::string> s_Scripts;   // read when the popup opens
			if (!UI::PickerMenu::Begin("##AddScript")) return;
			if (ImGui::IsWindowAppearing()) {
				s_Scripts = ProjectScripts();
				// (the items of a folder go together)
				std::sort(s_Scripts.begin(), s_Scripts.end(), [](const std::string& a, const std::string& b) {
					const std::filesystem::path x(a), y(b);
					return std::pair(x.parent_path(), x.filename()) < std::pair(y.parent_path(), y.filename());
				});
			}
			if (s_Scripts.empty()) ImGui::TextDisabled("No scripts yet: right-click in the Content Browser, Create, Script");
			else {
				std::vector<UI::PickerItem> items;
				for (const std::string& script : s_Scripts) {
					const std::filesystem::path path(script);
					const std::string folder = path.parent_path().generic_string();
					items.push_back({ folder.empty() ? "Assets" : folder, path.stem().string(), script, UI::Icon::AssetScript, IM_COL32(110, 210, 150, 255),
						[&component, &script] { AddScriptTo(component, script); } });
				}
				UI::PickerMenu::Draw("AddScript", "Which script?", items);
			}
			UI::PickerMenu::End();
		}
	}

	void DrawScript(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<ScriptComponent>("Script", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "C++ Scripts");
			ComponentDrawer::BeginIndent();

			for (size_t i = 0; i < component.GetScriptCount(); i++) {
				ScopedID scriptID((int)i);

				const std::string& scriptPath = component.GetScriptPath(i);
				std::filesystem::path path(scriptPath);
				std::string filename = path.filename().string();
				bool isLoaded = component.IsScriptLoaded(i);

				if (ComponentDrawer::BeginInfoCard("##ScriptCard" + std::to_string(i), 100.0f)) {
					{
						ScopedColor textColor(ImGuiCol_Text, ComponentStyle::HintColor());
						Text("Script #%d", (int)i + 1);
					}
					
					SameLine(ImGui::GetContentRegionAvail().x - 65);
					
					if (Button("Remove", ButtonVariant::Danger, ButtonSize::Small, Size(65, 0))) {
						component.RemoveScript(i);
						ComponentDrawer::EndInfoCard();
						break;
					}
					
					Separator();
					AddSpacing(SpacingValues::XS);
					
					{
						ScopedColor textColor(ImGuiCol_Text, ComponentStyle::AccentColor());
						Text("File:");
					}
					SameLine();
					TextWrapped(filename, TextVariant::Primary);
					
					AddSpacing(SpacingValues::XS);
					
					const auto resolved = ScriptBuild::ResolveScriptPath(scriptPath);
					const auto build = ScriptBuild::GetStatus(resolved);

					Text("Status:");
					SameLine();
					if (isLoaded) {
						TextStyled("Running", TextVariant::Success);
					}
					else if (build.State == ScriptBuildState::Compiling) {
						TextStyled("Compiling...", TextVariant::Warning);
					}
					else if (build.State == ScriptBuildState::Failed) {
						TextStyled(std::to_string(build.Errors.size()) + " error(s)", TextVariant::Danger);
					}
					else if (!ScriptBuild::NeedsCompile(resolved)) {
						TextStyled(build.Seconds > 0.0f ? "Compiled (" + std::to_string((int)(build.Seconds * 10) / 10.0f).substr(0, 4) + " s)" : "Up to date",
							TextVariant::Success);
					}
					else {
						TextStyled("Needs compile", TextVariant::Warning);
					}

					SameLine(ImGui::GetContentRegionAvail().x - 130);
					if (Button("Edit", ButtonVariant::Default, ButtonSize::Small, Size(55, 0))) AssetFiles::OpenCode(resolved);
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Opens it in Visual Studio, in the solution of the project");
					SameLine();
					ImGui::BeginDisabled(build.State == ScriptBuildState::Compiling);
					if (Button("Compile", ButtonVariant::Default, ButtonSize::Small, Size(70, 0))) {
						ScriptBuild::CompileAsync(resolved);
					}
					ImGui::EndDisabled();
				}
				ComponentDrawer::EndInfoCard();

				// Compiler errors (first few lines; the full output is in the Console)
				{
					const auto build = ScriptBuild::GetStatus(ScriptBuild::ResolveScriptPath(scriptPath));
					if (build.State == ScriptBuildState::Failed) {
						ScopedColor errColor(ImGuiCol_Text, Colors::Danger());
						for (size_t e = 0; e < build.Errors.size() && e < 6; e++) {
							std::string line = build.Errors[e];
							auto pos = line.find_last_of("\\/");
							if (pos != std::string::npos && pos < line.find(':', 3)) line = line.substr(pos + 1);
							TextWrapped(line, TextVariant::Primary);
						}
					}
				}

				// Public variables
				if (i >= component.FieldOverrides.size()) component.FieldOverrides.resize(component.GetScriptCount());
				ScriptPlugin* plugin = (i < component.ScriptPluginInstances.size())
					? static_cast<ScriptPlugin*>(component.ScriptPluginInstances[i]) : nullptr;

				if (plugin && plugin->IsLoaded() && plugin->GetModule()) {
					auto vars = plugin->GetModule()->GetPublicVariables();
					if (!vars.empty()) {
						ComponentDrawer::DrawSectionHeader("", "Variables (live)");
						for (const auto& var : vars) DrawLiveScriptVariable(var);
					}
				}
				else {
					const auto& fields = ScriptReflection::GetFields(ScriptBuild::ResolveScriptPath(scriptPath));
					if (!fields.empty()) {
						ComponentDrawer::DrawSectionHeader("", "Variables");
						for (const auto& field : fields) DrawScriptField(field, component.FieldOverrides[i]);
					}
				}
				AddSpacing(SpacingValues::XS);
			}

			// Add Script button
			{
				ScopedColor colors({
					{ImGuiCol_Button, ComponentStyle::BgMedium()},
					{ImGuiCol_Border, ComponentStyle::AccentColor()}
				});
				ScopedStyle borderSize(ImGuiStyleVar_FrameBorderSize, 1.0f);
				
				if (Button("+ Add Script", ButtonVariant::Default, ButtonSize::Large, Size(-1, 35)))
					ImGui::OpenPopup("##AddScript");
			}

			// Drag and drop
			void* payloadData = nullptr;
			if (ComponentDrawer::AcceptDropPayload("CONTENT_BROWSER_ITEM", &payloadData)) {
				ContentBrowserPayload* data = (ContentBrowserPayload*)payloadData;
				std::string ext = data->Extension;
				if (ext == ".cpp") AddScriptTo(component, Project::StoredAssetPath(data->FilePath));
				else LNX_LOG_WARN("Only .cpp files are valid C++ scripts");
			}
			DrawAddScriptPopup(component);

			ComponentDrawer::EndIndent();

			if (component.GetScriptCount() > 0) {
				AddSpacing(SpacingValues::XS);
				TextWrapped("Expose variables with RegisterVar(\"Name\", &member) in Start(). Right-click an edited value to reset it.", TextVariant::Muted);
			}
		});
	}

}
