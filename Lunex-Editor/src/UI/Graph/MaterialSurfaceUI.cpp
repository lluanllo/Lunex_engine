#include "stpch.h"
#include "MaterialSurfaceUI.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"

#include "NodeGraphEditor.h"
#include "NodeGraphStyle.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "../../Editor/Undo/UndoDocuments.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"
#include "Renderer/Texture.h"
#include "Renderer/Textures/TextureLibrary.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <glm/gtc/type_ptr.hpp>

#include <filesystem>
#include <set>

namespace Lunex::UI {

	using namespace Graph;

	namespace {
		struct Context {
			NodeGraph& Root;
			bool Changed = false;
			// Structural edits are applied after drawing (they invalidate Node pointers)
			std::function<void(NodeGraph&)> Edit;
		};

		const NodeTypeInfo* InfoOf(const NodeGraph& g, const Node& n) { return g.GetTypeInfo(n.TypeName); }

		bool PinShown(const NodeGraph& g, const Node& n, const Pin& p) {
			const NodeTypeInfo* info = InfoOf(g, n);
			return !info || !info->PinVisible || info->PinVisible(n, p);
		}

		// Left column: label (right aligned like Blender), right column: value
		float LabelWidth(int depth) { return std::max(60.0f, ImGui::GetContentRegionAvail().x * 0.40f - depth * 4.0f); }

		void RowLabel(const char* text, float width) {
			const float h = ImGui::GetFrameHeight();
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const ImVec2 size = ImGui::CalcTextSize(text);
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->PushClipRect(p, ImVec2(p.x + width, p.y + h), true);
			dl->AddText(ImVec2(p.x + std::max(0.0f, width - size.x - 8.0f), p.y + (h - size.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), text);
			dl->PopClipRect();
			ImGui::Dummy(ImVec2(width, h));
			ImGui::SameLine(0.0f, 0.0f);
		}

		// Colored socket dot (filled = linked). Returns true when clicked
		bool SocketDot(const Pin& pin, bool linked) {
			const float h = ImGui::GetFrameHeight();
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const bool clicked = ImGui::InvisibleButton("##dot", ImVec2(h * 0.8f, h));
			const ImVec4 c = PinTypeColor(pin.Type);
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 center(p.x + h * 0.4f, p.y + h * 0.5f);
			const float r = ImGui::IsItemHovered() ? 6.0f : 5.0f;
			if (linked) dl->AddCircleFilled(center, r, ImGui::ColorConvertFloat4ToU32(c));
			else dl->AddCircle(center, r, ImGui::ColorConvertFloat4ToU32(c), 0, 1.5f);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s: click to plug a node", pin.DisplayName().c_str());
			ImGui::SameLine(0.0f, 2.0f);
			return clicked;
		}

		// Node with an output that fits `pin`: exact type first
		ID BestOutput(const NodeGraph& g, const Node& node, const Pin& pin) {
			ID any = 0;
			for (const auto& o : node.Outputs) {
				if (o.Name == NewSocketPin || !PinShown(g, node, o)) continue;
				if (o.Type == pin.Type) return o.PinID;
				if (!any && ArePinTypesCompatible(o.Type, pin.Type)) any = o.PinID;
			}
			return any;
		}

		void PlugNode(NodeGraph& g, ID pinID, const std::string& type) {
			const Node* owner = g.FindPinOwner(pinID);
			if (!owner) return;
			const glm::vec2 at = owner->Position - glm::vec2(320.0f, 0.0f);
			Node* node = g.AddNode(type, at);
			if (!node) return;
			const ID nodeID = node->NodeID;
			const Pin* pin = g.FindPin(pinID);
			const ID out = pin ? BestOutput(g, *g.FindNode(nodeID), *pin) : 0;
			if (!out) { g.RemoveNode(nodeID); return; }
			g.Connect(out, pinID);
		}

		void Unplug(NodeGraph& g, ID pinID, bool removeNode) {
			const Link* link = g.GetLinkInto(pinID);
			if (!link) return;
			const Node* source = g.FindPinOwner(link->FromPin);
			const ID sourceID = source ? source->NodeID : 0;
			g.RemoveLink(link->LinkID);
			if (!removeNode || !sourceID) return;
			// Only when nothing else uses the node
			const Node* n = g.FindNode(sourceID);
			if (!n) return;
			for (const auto& o : n->Outputs)
				for (const auto& l : g.GetLinks()) if (l.FromPin == o.PinID) return;
			g.RemoveNode(sourceID);
		}

		// Menu of the dot: nodes by category, remove, disconnect
		void PlugMenu(Context& ctx, const Pin& pin, bool linked) {
			if (!PickerMenu::Begin("##plug")) return;
			const ID pinID = pin.PinID;
			std::vector<PickerItem> items;
			if (linked) {
				const ImU32 gray = IM_COL32(200, 200, 200, 255);
				items.push_back({ "Linked", "Remove", "Unplugs the node, and deletes it when nothing else uses it", Icon::Trash, IM_COL32(230, 90, 90, 255),
					[&ctx, pinID] { ctx.Edit = [pinID](NodeGraph& g) { Unplug(g, pinID, true); }; } });
				items.push_back({ "Linked", "Disconnect", "Unplugs the link and keeps the node", Icon::Link, gray,
					[&ctx, pinID] { ctx.Edit = [pinID](NodeGraph& g) { Unplug(g, pinID, false); }; } });
			}
			const NodeRegistry& reg = MaterialGraph::GetRegistry();
			std::vector<std::string> categories;
			auto fits = [&](const NodeTypeInfo* info) {
				if (!info || info->HiddenInMenu || info->Unique || info->Category == "Legacy" || info->Category == "Output") return false;
				if ((pin.Type == PinType::Shader) != (info->Category == "Shader")) return false;
				return true;
			};
			for (const auto& t : reg.GetOrder()) {
				const NodeTypeInfo* info = reg.Get(t);
				if (fits(info) && std::find(categories.begin(), categories.end(), info->Category) == categories.end()) categories.push_back(info->Category);
			}
			for (const auto& category : categories) {
				const ImVec4 c = CategoryColor(category);
				const ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(std::min(1.0f, c.x + 0.45f), std::min(1.0f, c.y + 0.45f), std::min(1.0f, c.z + 0.45f), 1.0f));
				for (const auto& t : reg.GetOrder()) {
					const NodeTypeInfo* info = reg.Get(t);
					if (!fits(info) || info->Category != category) continue;
					items.push_back({ category, info->Title, info->Description, Icon::AssetShader, color,
						[&ctx, pinID, t] { ctx.Edit = [pinID, t](NodeGraph& g) { PlugNode(g, pinID, t); }; } });
				}
			}
			PickerMenu::Draw("MaterialPlug", "Which node?", items);
			PickerMenu::End();
		}

		bool ImageRow(Node& node, float labelWidth) {
			bool changed = false;
			std::string& path = node.Properties["Path"];
			RowLabel("Image", labelWidth + ImGui::GetFrameHeight() * 0.8f + 2.0f);
			const float size = 48.0f;
			const ImVec2 p = ImGui::GetCursorScreenPos();
			Ref<Texture2D> thumb;
			if (!path.empty()) {
				Ref<Texture2D> texture = TextureLibrary::Load(path);
				if (texture->IsLoaded()) thumb = texture;
			}
			ImGui::BeginGroup();
			if (thumb) ImGui::Image((ImTextureID)(intptr_t)thumb->GetRendererID(), ImVec2(size, size), ImVec2(0, 1), ImVec2(1, 0));
			else {
				ImGui::InvisibleButton("##noimage", ImVec2(size, size));
				ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + size, p.y + size), IM_COL32(110, 110, 110, 255), 4.0f);
			}
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					std::string ext = data->Extension;
					for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
					if (!data->IsDirectory && (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".hdr" || ext == ".bmp")) { path = data->FilePath; changed = true; }
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::SameLine();
			ImGui::BeginGroup();
			ImGui::TextUnformatted(path.empty() ? "No image" : std::filesystem::path(path).filename().string().c_str());
			if (ImGui::SmallButton("Open")) {
				const std::string file = FileDialogs::OpenFile("Images (*.png;*.jpg;*.tga;*.bmp)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0");
				if (!file.empty()) { path = file; changed = true; }
			}
			if (!path.empty()) { ImGui::SameLine(); if (ImGui::SmallButton("Clear")) { path.clear(); changed = true; } }
			ImGui::EndGroup();
			ImGui::EndGroup();
			if (changed && !path.empty()) node.Properties["Color Space"] = MaterialGraph::GuessColorSpace(path);
			return changed;
		}

		void DrawNodeSockets(Context& ctx, Node& node, int depth);

		void DrawSocketRow(Context& ctx, Node& node, Pin& pin, int depth) {
			NodeGraph& g = ctx.Root;
			ImGui::PushID(static_cast<int>(pin.PinID));
			const float indent = depth * 12.0f;
			ImGui::Dummy(ImVec2(indent, 0.0f));
			ImGui::SameLine(0.0f, 0.0f);

			const Link* link = g.GetLinkInto(pin.PinID);
			auto [source, sourcePin] = g.GetSource(pin.PinID);
			bool open = false;
			const float h = ImGui::GetFrameHeight();
			// Unfold arrow of a linked node
			if (link && source) {
				ImGuiStorage* storage = ImGui::GetStateStorage();
				const ImGuiID key = ImGui::GetID("##open");
				open = storage->GetBool(key, depth < 1);
				const ImVec2 p = ImGui::GetCursorScreenPos();
				if (ImGui::InvisibleButton("##arrow", ImVec2(14.0f, h))) { open = !open; storage->SetBool(key, open); }
				ImGui::RenderArrow(ImGui::GetWindowDrawList(), ImVec2(p.x, p.y + h * 0.25f), ImGui::GetColorU32(ImGuiCol_Text), open ? ImGuiDir_Down : ImGuiDir_Right, 0.7f);
			}
			else ImGui::Dummy(ImVec2(14.0f, h));
			ImGui::SameLine(0.0f, 0.0f);

			const float labelWidth = std::max(40.0f, ImGui::GetContentRegionAvail().x * 0.42f - indent * 0.4f);
			RowLabel(pin.DisplayName().c_str(), labelWidth);
			if (SocketDot(pin, link != nullptr)) ImGui::OpenPopup("##plug");
			PlugMenu(ctx, pin, link != nullptr);
			const float width = std::max(30.0f, ImGui::GetContentRegionAvail().x);

			if (link && source) {
				std::string name = source->Title;
				if (sourcePin && source->Outputs.size() > 1) name += " | " + sourcePin->DisplayName();
				if (ImGui::Button(name.c_str(), ImVec2(width, 0.0f))) ImGui::OpenPopup("##plug");
				if (open) {
					if (Node* child = g.FindNode(source->NodeID); child && depth < 8) DrawNodeSockets(ctx, *child, depth + 1);
				}
			}
			else if (pin.HideValue || pin.Type == PinType::Shader) {
				ImGui::BeginDisabled();
				ImGui::Button(pin.Type == PinType::Shader ? "None" : "Default", ImVec2(width, 0.0f));
				ImGui::EndDisabled();
			}
			else {
				switch (pin.Type) {
					case PinType::Float:
						ctx.Changed |= ValueSlider("##v", "", &pin.DefaultValue.x, pin.Range.x, pin.Range.y, width);
						break;
					case PinType::Color:
					case PinType::Texture: {
						if (ImGui::ColorButton("##c", ImVec4(pin.DefaultValue.r, pin.DefaultValue.g, pin.DefaultValue.b, pin.DefaultValue.a), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_Float, ImVec2(width, h)))
							ImGui::OpenPopup("##picker");
						if (ContextMenu::Begin("##picker")) {
							ctx.Changed |= ImGui::ColorPicker4("##p", glm::value_ptr(pin.DefaultValue), ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
							ContextMenu::End();
						}
						break;
					}
					case PinType::Vec2:
					case PinType::Vec3:
						ImGui::SetNextItemWidth(width);
						ctx.Changed |= ImGui::DragFloat3("##vec", glm::value_ptr(pin.DefaultValue), 0.01f);
						break;
					default: break;
				}
			}
			ImGui::PopID();
		}

		void DrawNodeSockets(Context& ctx, Node& node, int depth) {
			NodeGraph& g = ctx.Root;
			const NodeTypeInfo* info = InfoOf(g, node);
			ImGui::PushID(static_cast<int>(node.NodeID));
			const float pad = depth * 12.0f + 14.0f;
			const float labelWidth = std::max(40.0f, (ImGui::GetContentRegionAvail().x - pad) * 0.42f - depth * 4.8f);
			const std::string& t = node.TypeName;

			auto begin = [&] { ImGui::Dummy(ImVec2(pad, 0.0f)); ImGui::SameLine(0.0f, 0.0f); };
			if (t == MaterialGraph::ImageTexture || t == MaterialGraph::TextureNode || t == MaterialGraph::EnvironmentTexture || t == MaterialGraph::ParallaxNode) { begin(); ctx.Changed |= ImageRow(node, labelWidth); }
			if (info) {
				for (const auto& e : info->Enums) {
					auto found = node.Properties.find(e.Key);
					const std::string value = (found != node.Properties.end() && !found->second.empty()) ? found->second : (e.Options.empty() ? "" : e.Options[0]);
					begin();
					RowLabel(e.Key.c_str(), labelWidth + ImGui::GetFrameHeight() * 0.8f + 2.0f);
					ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
					if (ImGui::BeginCombo(("##" + e.Key).c_str(), value.c_str())) {
						for (const auto& o : e.Options)
							if (ImGui::Selectable(o.c_str(), o == value)) { node.Properties[e.Key] = o; ctx.Changed = true; }
						ImGui::EndCombo();
					}
				}
			}
			if (t == MaterialGraph::ValueNode || t == MaterialGraph::FloatNode) {
				begin();
				RowLabel("Value", labelWidth + ImGui::GetFrameHeight() * 0.8f + 2.0f);
				ctx.Changed |= ValueSlider("##value", "", &node.Value.x, 0.0f, 0.0f, ImGui::GetContentRegionAvail().x);
			}
			if (t == MaterialGraph::RGBNode || t == MaterialGraph::ColorNode) {
				begin();
				RowLabel("Color", labelWidth + ImGui::GetFrameHeight() * 0.8f + 2.0f);
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
				ctx.Changed |= ImGui::ColorEdit4("##rgb", glm::value_ptr(node.Value), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_PickerHueWheel);
			}

			// Sockets without panel first, then the panels (Subsurface, Specular, Coat...) collapsed
			std::vector<std::string> panels;
			for (auto& pin : node.Inputs) {
				if (!PinShown(g, node, pin) || pin.Name == NewSocketPin) continue;
				if (!pin.Panel.empty()) {
					if (std::find(panels.begin(), panels.end(), pin.Panel) == panels.end()) panels.push_back(pin.Panel);
					continue;
				}
				DrawSocketRow(ctx, node, pin, depth);
			}
			for (const auto& panel : panels) {
				ImGui::Dummy(ImVec2(pad - 10.0f, 0.0f));
				ImGui::SameLine(0.0f, 0.0f);
				if (!ImGui::TreeNodeEx(panel.c_str(), ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding)) continue;
				for (auto& pin : node.Inputs)
					if (pin.Panel == panel && PinShown(g, node, pin)) DrawSocketRow(ctx, node, pin, depth);
			}
			ImGui::PopID();
		}
	}

	bool DrawMaterialSurface(const Ref<MaterialAsset>& material) {
		if (!material) return false;
		std::shared_ptr<NodeGraph> graph = material->EnsureNodeGraph();
		if (!graph) return false;
		UndoDocuments::TrackGraph(material->GetName(), graph, [weak = std::weak_ptr<MaterialAsset>(material)] {
			Ref<MaterialAsset> m = weak.lock();
			if (!m) return;
			m->RebuildGraph();
			m->MarkDirty();
			if (!m->GetPath().empty()) m->Save();
		});
		Context ctx{ *graph };
		Node* output = graph->FindNodeByType(MaterialGraph::MaterialOutput);
		ImGui::PushID(material.get());
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 3.0f));
		if (output) {
			if (Pin* surface = output->FindInput("Surface")) DrawSocketRow(ctx, *output, *surface, 0);
			if (Pin* disp = output->FindInput("Displacement")) DrawSocketRow(ctx, *output, *disp, 0);
			// How alpha / transmission are rendered
			if (const NodeTypeInfo* info = InfoOf(*graph, *output)) {
				for (const auto& e : info->Enums) {
					if (e.Key != "Render Method") continue;
					ImGui::Dummy(ImVec2(14.0f, 0.0f));
					ImGui::SameLine(0.0f, 0.0f);
					RowLabel("Render Method", ImGui::GetContentRegionAvail().x * 0.42f + ImGui::GetFrameHeight() * 0.8f + 2.0f);
					auto it = output->Properties.find(e.Key);
					const std::string value = it != output->Properties.end() && !it->second.empty() ? it->second : e.Options[0];
					ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
					if (ImGui::BeginCombo("##method", value.c_str())) {
						for (const auto& o : e.Options) if (ImGui::Selectable(o.c_str(), o == value)) { output->Properties[e.Key] = o; ctx.Changed = true; }
						ImGui::EndCombo();
					}
				}
			}
		}
		else ImGui::TextDisabled("The material has no Material Output node.");
		ImGui::PopStyleVar();
		ImGui::PopID();

		if (ctx.Edit) { ctx.Edit(*graph); ctx.Changed = true; }
		// Compiled at once; written to disk when the edit ends
		static std::set<Ref<MaterialAsset>> s_Unsaved;
		if (ctx.Changed) {
			graph->Touch();
			material->RebuildGraph();
			material->MarkDirty();
			s_Unsaved.insert(material);
		}
		if (!s_Unsaved.empty() && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			for (const auto& m : s_Unsaved) if (!m->GetPath().empty()) m->Save();
			s_Unsaved.clear();
		}
		return ctx.Changed;
	}

}
