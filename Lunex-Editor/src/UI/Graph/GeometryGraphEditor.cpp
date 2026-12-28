#include "stpch.h"
#include "GeometryGraphEditor.h"
#include "NodeWidgets.h"

#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"
#include "Utils/PlatformUtils.h"

#include "UI/Controls/UIText.h"

#include <imgui.h>

#include <algorithm>
#include <filesystem>

namespace Lunex::UI {

	using namespace Graph;

	namespace {
		constexpr const char* kSetMaterial = "Geo.SetMaterial";
		constexpr const char* kImageTexture = "Geo.ImageTexture";
		constexpr const char* kObjectInfo = "Geo.ObjectInfo";
		constexpr const char* kSampleTerrain = "Geo.SampleTerrain";

		std::string Lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }
		bool IsImage(const std::string& ext) { return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".hdr" || ext == ".bmp" || ext == ".exr"; }

		// Stored relative to the project's assets (the scene and the .lugeo move with the project)
		std::string Stored(const std::filesystem::path& path) {
			if (Project::GetActive()) {
				std::error_code ec;
				const auto relative = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
				if (!ec && !relative.empty() && relative.native()[0] != '.') return relative.generic_string();
			}
			return path.generic_string();
		}

		// A Content Browser file of one of `extensions` dropped on the last item
		bool AcceptFile(const std::function<bool(const std::string& ext)>& accepts, std::string& path) {
			bool accepted = false;
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (!data->IsDirectory && accepts(Lower(data->Extension))) { path = Stored(data->FilePath); accepted = true; }
				}
				ImGui::EndDragDropTarget();
			}
			return accepted;
		}

		// Label on the left, a button showing the file on the right (Blender's ID fields)
		bool FileButton(const char* label, const std::string& path, const char* empty, float width) {
			const float labelWidth = std::min(ImGui::CalcTextSize(label).x + 8.0f, width * 0.4f);
			const ImVec2 p = ImGui::GetCursorScreenPos();
			ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f));
			ImGui::TextUnformatted(label);
			ImGui::SetCursorScreenPos(ImVec2(p.x + labelWidth, p.y));
			const float buttonWidth = width - labelWidth;
			const std::string name = path.empty() ? std::string(empty) : std::filesystem::path(path).stem().string();
			const bool clicked = ImGui::Button(FitText(name, buttonWidth - 8.0f).c_str(), ImVec2(buttonWidth, 0.0f));
			if (ImGui::IsItemHovered() && !path.empty()) ImGui::SetTooltip("%s\nRight-click to clear", path.c_str());
			return clicked;
		}
	}

	GeometryGraphEditor::GeometryGraphEditor(Config config) : m_Config(std::move(config)) {
		GraphWorkspace::Config workspace;
		workspace.EditorID = "GeometryNodes";
		workspace.RootName = "Geometry";
		workspace.DocumentName = "geometry nodes";
		workspace.OutputType = GroupOutputType;
		workspace.LibraryFilter = "Geometry nodes and node groups (*.lugeo;*.lunodegroup)\0*.lugeo;*.lunodegroup\0";
		workspace.Tip = "The Group Input brings the entity's mesh; the Group Output's Geometry is what the entity shows. "
			"The other inputs of the Interface are set per entity in its Geometry Nodes component.";
		workspace.Hints = "Shift+A Add | G Move | Ctrl+C / Ctrl+V Copy, paste (between graphs) | Ctrl+G Group, Tab or double-click enter, Tab exit | Ctrl+RMB drag Cut links | "
			"Shift+RMB drag Reroute | Drop node on link: insert | Drop material: Set Material | Drop image: Image Texture | F Link | Ctrl+X Dissolve | "
			"Alt+RMB Lazy connect | Ctrl+H Hide sockets";
		workspace.InterfaceTypes = { { "Geometry", PinType::Geometry }, { "Float", PinType::Float }, { "Integer", PinType::Int }, { "Boolean", PinType::Bool },
			{ "Vector", PinType::Vec3 }, { "Color", PinType::Color }, { "String", PinType::String }, { "Material", PinType::Material } };
		workspace.RootInterface = true;
		workspace.Root = m_Config.Root;
		workspace.OnChanged = m_Config.OnChanged;
		workspace.DrawPinValue = [this](Node& node, Pin& pin, float width, bool& changed) { return AssetField(node, pin, width, changed); };
		m_Workspace = std::make_unique<GraphWorkspace>(std::move(workspace));

		NodeGraphConfig& canvas = Editor().Config;
		canvas.DrawInputValue = [this](Node& node, Pin& pin, float width, bool& changed) { return AssetField(node, pin, width, changed); };
		canvas.DrawNodeBody = [this](Node& node) {
			if (node.TypeName == "Geo.ColorRamp") return RampWidget(node, Editor());
			if (node.TypeName == "Geo.FloatCurve") return CurveWidget(node, { "V" }, 0.0f, 1.0f);
			return false;
		};
		canvas.OnCanvasDrop = [this](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) { return CanvasDrop(g, payload, at); };
		canvas.GetNodeBadge = m_Config.NodeMessage;
	}

	GeometryGraphEditor::~GeometryGraphEditor() = default;

	bool GeometryGraphEditor::AssetField(Node& node, Pin& pin, float width, bool& changed) {
		if (pin.Type == PinType::Material) { changed = MaterialField(pin, width); return true; }
		if (pin.Type != PinType::String) return false;
		if (node.TypeName == "Geo.Nature") { changed = NatureField(pin, width); return true; }
		if (pin.Name == "Image") { changed = ImageField(pin, width); return true; }
		if ((node.TypeName == kObjectInfo || node.TypeName == kSampleTerrain) && pin.Name == "Object") { changed = EntityField(pin, width); return true; }
		return false;
	}

	bool GeometryGraphEditor::MaterialField(Pin& pin, float width) {
		bool changed = false;
		if (FileButton(pin.DisplayName().c_str(), pin.StringValue, "Entity's material", width)) {
			const std::string file = FileDialogs::OpenFile("Materials (*.lumat)\0*.lumat\0");
			if (!file.empty()) { pin.StringValue = Stored(file); changed = true; }
		}
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !pin.StringValue.empty()) { pin.StringValue.clear(); changed = true; }
		changed |= AcceptFile([](const std::string& ext) { return ext == ".lumat"; }, pin.StringValue);
		return changed;
	}

	bool GeometryGraphEditor::ImageField(Pin& pin, float width) {
		bool changed = false;
		if (FileButton(pin.DisplayName().c_str(), pin.StringValue, "No image", width)) {
			const std::string file = FileDialogs::OpenFile("Images (*.png;*.jpg;*.tga;*.bmp;*.hdr;*.exr)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.hdr;*.exr\0");
			if (!file.empty()) { pin.StringValue = Stored(file); changed = true; }
		}
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !pin.StringValue.empty()) { pin.StringValue.clear(); changed = true; }
		changed |= AcceptFile(IsImage, pin.StringValue);
		return changed;
	}

	bool GeometryGraphEditor::NatureField(Pin& pin, float width) {
		bool changed = false;
		if (FileButton(pin.DisplayName().c_str(), pin.StringValue, "Choose or drop", width)) {
			const std::string file = FileDialogs::OpenFile("Nature (*.lunature)\0*.lunature\0");
			if (!file.empty()) { pin.StringValue = Stored(file); changed = true; }
		}
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !pin.StringValue.empty()) { pin.StringValue.clear(); changed = true; }
		changed |= AcceptFile([](const std::string& ext) { return ext == ".lunature"; }, pin.StringValue);
		return changed;
	}

	bool GeometryGraphEditor::EntityField(Pin& pin, float width) {
		const float labelWidth = std::min(ImGui::CalcTextSize(pin.DisplayName().c_str()).x + 8.0f, width * 0.4f);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f));
		ImGui::TextUnformatted(pin.DisplayName().c_str());
		ImGui::SetCursorScreenPos(ImVec2(p.x + labelWidth, p.y));
		const float buttonWidth = width - labelWidth;
		const std::string name = pin.StringValue.empty() ? std::string("None") : pin.StringValue;
		if (ImGui::Button(FitText(name, buttonWidth - 8.0f).c_str(), ImVec2(buttonWidth, 0.0f)) && m_Config.EntityNames) {
			// Popups can't open inside the canvas: the editor opens it at the mouse
			std::vector<std::string> names = m_Config.EntityNames();
			std::sort(names.begin(), names.end());
			const ID pinID = pin.PinID;
			Editor().RequestPopup([names, pinID](NodeGraph& graph) {
				bool picked = false;
				for (auto& node : graph.GetNodes())
					for (auto& in : node.Inputs) {
						if (in.PinID != pinID) continue;
						if (ImGui::MenuItem("None", nullptr, in.StringValue.empty())) { in.StringValue.clear(); picked = true; }
						ImGui::Separator();
						for (const auto& n : names)
							if (ImGui::MenuItem(n.c_str(), nullptr, n == in.StringValue)) { in.StringValue = n; picked = true; }
					}
				return picked;
			});
		}
		return false;
	}

	// A material: Set Material with it; an image: Image Texture; a saved group: appended
	bool GeometryGraphEditor::CanvasDrop(NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
		const auto* data = static_cast<const ContentBrowserPayload*>(payload.Data);
		if (data->IsDirectory) return false;
		const std::string ext = Lower(data->Extension);
		if (ext == ".lunodegroup") return Library().AppendFile(g, data->FilePath, at);
		const char* type = ext == ".lumat" ? kSetMaterial : IsImage(ext) ? kImageTexture : nullptr;
		if (!type) return false;
		Node* node = g.AddNode(type, at);
		if (!node) return false;
		if (Pin* pin = node->FindInput(ext == ".lumat" ? "Material" : "Image")) pin->StringValue = Stored(data->FilePath);
		return true;
	}

}
