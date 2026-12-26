#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/ContextMenu.h"

#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/UIText.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/Geometry/GeometryNodesPanel.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Project/Project.h"
#include "Scene/Components.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <filesystem>

// Geometry Nodes: the graph, the values of its interface on this entity, the last evaluation

namespace Lunex::Inspectors {

	namespace {
		std::string Stored(const std::filesystem::path& path) {
			if (Project::GetActive()) {
				std::error_code ec;
				const auto relative = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
				if (!ec && !relative.empty() && relative.native()[0] != '.') return relative.generic_string();
			}
			return path.generic_string();
		}

		// A Content Browser file with `extension` dropped on the last item
		bool AcceptDrop(const char* extension, std::string& path) {
			bool accepted = false;
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (!data->IsDirectory && std::string(data->Extension) == extension) { path = Stored(data->FilePath); accepted = true; }
				}
				ImGui::EndDragDropTarget();
			}
			return accepted;
		}

		// One interface input; true when the value changed
		bool SocketField(const Graph::InterfaceSocket& socket, glm::vec4& value, std::string& text) {
			const std::string id = "##" + socket.Name;
			ImGui::SetNextItemWidth(-FLT_MIN);
			const bool ranged = socket.Range.y > socket.Range.x;
			switch (socket.Type) {
				case Graph::PinType::Float:
					return ImGui::DragFloat(id.c_str(), &value.x, 0.01f, ranged ? socket.Range.x : 0.0f, ranged ? socket.Range.y : 0.0f);
				case Graph::PinType::Int: {
					int v = static_cast<int>(std::round(value.x));
					if (!ImGui::DragInt(id.c_str(), &v, 0.1f, ranged ? static_cast<int>(socket.Range.x) : 0, ranged ? static_cast<int>(socket.Range.y) : 0)) return false;
					value.x = static_cast<float>(v);
					return true;
				}
				case Graph::PinType::Bool: {
					bool v = value.x != 0.0f;
					if (!UI::Checkbox(id.c_str(), &v)) return false;
					value.x = v ? 1.0f : 0.0f;
					return true;
				}
				case Graph::PinType::Vec2:
				case Graph::PinType::Vec3:
					return ImGui::DragFloat3(id.c_str(), glm::value_ptr(value), 0.01f);
				case Graph::PinType::Color:
					return ImGui::ColorEdit4(id.c_str(), glm::value_ptr(value), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaBar);
				case Graph::PinType::String: {
					char buffer[256];
					strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
					if (!ImGui::InputText(id.c_str(), buffer, sizeof(buffer))) return false;
					text = buffer;
					return true;
				}
				case Graph::PinType::Material: {
					const std::string name = text.empty() ? std::string("Entity's material") : std::filesystem::path(text).stem().string();
					bool changed = false;
					ImGui::Button(UI::FitText(name, ImGui::GetContentRegionAvail().x - 8.0f).c_str(), ImVec2(-FLT_MIN, 0.0f));
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drop a .lumat here. Right-click: entity's material");
					if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !text.empty()) { text.clear(); changed = true; }
					changed |= AcceptDrop(".lumat", text);
					return changed;
				}
				default:
					return false;
			}
		}

		bool IsText(Graph::PinType type) { return type == Graph::PinType::String || type == Graph::PinType::Material; }

		void DrawInterface(GeometryNodesComponent& component, const GeometryNodes::GeometryNodesAsset& asset) {
			using namespace UI;
			bool header = false;
			for (const Graph::InterfaceSocket& socket : asset.Graph->GetInterfaceInputs()) {
				if (socket.Type == Graph::PinType::Geometry) continue;   // the entity's mesh
				if (!header) { ComponentDrawer::DrawSectionHeader("", "Inputs"); header = true; }
				const bool text = IsText(socket.Type);
				const auto value = component.Values.find(socket.Name);
				const auto stored = component.Texts.find(socket.Name);
				const bool changedHere = text ? stored != component.Texts.end() : value != component.Values.end();
				glm::vec4 v = value != component.Values.end() ? value->second : socket.Default;
				std::string s = stored != component.Texts.end() ? stored->second : std::string();

				BeginPropertyRow(socket.Name, changedHere ? "Changed on this entity (right-click the name to reset)" : nullptr);
				if (SocketField(socket, v, s)) {
					if (text) component.Texts[socket.Name] = s;
					else component.Values[socket.Name] = v;
				}
				EndPropertyRow();
				if (changedHere && UI::ContextMenu::BeginForLastItem(("##reset" + socket.Name).c_str())) {
					if (UI::ContextMenu::Item("Reset to the graph's default", UI::Icon::Undo)) { component.Values.erase(socket.Name); component.Texts.erase(socket.Name); }
					UI::ContextMenu::End();
				}
			}
		}

		void DrawState(const GeometryNodesState& state) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Result");
			if (state.Result) TextWrapped(std::to_string(state.Triangles) + " triangles" + (state.UsesTime ? ", animated (Scene Time)" : ""), TextVariant::Muted);
			if (state.Particles.HasEmitters()) TextWrapped(GeometryNodesPanel::ParticleSummary(state), TextVariant::Muted);
			for (const auto& error : state.Errors) TextWrapped("! " + error.Text, TextVariant::Warning);
		}
	}

	void DrawGeometryNodes(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<GeometryNodesComponent>("Geometry Nodes", entity, [entity](auto& component) mutable {
			ComponentDrawer::BeginIndent();
			if (component.GraphPath.empty()) {
				TextWrapped("Build this entity's mesh with nodes: primitives, curves, extrusions, scattering and instancing, materials per face, and particles.", TextVariant::Muted);
				if (ButtonBlock("New Geometry Nodes", ButtonVariant::Primary)) {
					const std::filesystem::path path = GeometryNodesPanel::CreateForEntity(entity.GetComponent<TagComponent>().Tag);
					component.GraphPath = Stored(path);
					if (auto* editor = GeometryNodesPanel::Get()) editor->Open(path);
				}
			}
			else {
				TextStyled(std::filesystem::path(component.GraphPath).filename().string(), TextVariant::Primary);
				if (ButtonBlock("Edit Nodes", ButtonVariant::Primary))
					if (auto* editor = GeometryNodesPanel::Get()) editor->Open(Project::ResolveAssetPath(component.GraphPath));
				if (Button("Remove Graph", ButtonVariant::Default, ButtonSize::Small)) component.GraphPath.clear();
				if (auto asset = GeometryNodes::GeometryNodesAsset::GetOrLoad(Project::ResolveAssetPath(component.GraphPath)); asset && asset->Graph)
					DrawInterface(component, *asset);
				DrawState(component.State);
				if (component.State.Particles.HasEmitters()) {
					PropertyCheckbox("Play On Start", component.PlayParticles, "The particles start with the game. Off: a script or blueprint plays them (Play Particles)");
					if (Button("Restart Particles", ButtonVariant::Default, ButtonSize::Small)) component.State.Particles.Restart();
				}
			}
			// Drop an existing .lugeo from the Content Browser
			AcceptDrop(GeometryNodes::kAssetExtension, component.GraphPath);
			ComponentDrawer::EndIndent();
		});
	}

}
