#include "stpch.h"
#include "MaterialGraphPanel.h"
#include "UI/Controls/ValueSlider.h"

#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "../Editor/Undo/UndoHistory.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Assets/Materials/MaterialExpressionNodes.h"
#include "Resources/Mesh/Model.h"
#include "Renderer/Texture.h"
#include "Utils/PlatformUtils.h"
#include "Log/Log.h"

#include "../UI/UICore.h"
#include "../UI/Graph/NodeWidgets.h"
#include "../UI/Lunexi/Component.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace Lunex {

	using namespace Graph;

	MaterialGraphPanel::MaterialGraphPanel() {
		m_Editor = std::make_unique<UI::NodeGraphEditor>("MaterialNodeEditor");
		m_Editor->Config.DrawNodeBody = [this](Node& node) { return DrawNodeBody(node); };
		m_Editor->Config.EnableGroups = true;
		m_NodePreviews = std::make_unique<MaterialGraph::NodePreviewRenderer>(128);
		m_Editor->Config.GetNodePreview = [this](Node& node, ImTextureID& texture, ImVec2& uv0, ImVec2& uv1) {
			if (!m_ShowNodePreviews) return false;
			// Like Blender's node previews: textures, colors, vectors, converters (not shaders / constants)
			const std::string& t = node.TypeName;
			if (t == MaterialGraph::ValueNode || t == MaterialGraph::RGBNode || t == MaterialGraph::TimeNode ||
				t == MaterialGraph::FloatNode || t == MaterialGraph::ColorNode || node.IsGroup() || node.IsReroute() ||
				t == GroupInputType || t == GroupOutputType) return false;
			if (const NodeTypeInfo* info = MaterialGraph::GetRegistry().Get(t); info && (info->Category == "Shader" || info->Category == "Output")) return false;
			uint32_t tex = 0;
			glm::vec2 a, b;
			if (!m_NodePreviews->GetTile(node.NodeID, tex, a, b)) return false;
			texture = (ImTextureID)(intptr_t)tex;
			uv0 = ImVec2(a.x, a.y);
			uv1 = ImVec2(b.x, b.y);
			return true;
		};
		// An image dropped from the Content Browser on the canvas: Image Texture node with it
		m_Editor->Config.OnCanvasDrop = [this](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
			const auto* data = static_cast<const ContentBrowserPayload*>(payload.Data);
			std::string ext = data->Extension;
			for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			if (!data->IsDirectory && ext == ".lunodegroup") return m_Library->AppendFile(g, data->FilePath, at);
			if (data->IsDirectory || !(ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".hdr" || ext == ".bmp")) return false;
			Node* img = g.AddNode(MaterialGraph::ImageTexture, at);
			if (!img) return false;
			img->Properties["Path"] = data->FilePath;
			img->Properties["Color Space"] = MaterialGraph::GuessColorSpace(data->FilePath);
			return true;
		};
		m_Library = std::make_unique<UI::NodeGroupLibrary>(*m_Editor,
			UI::NodeGroupLibrary::Config{ "NodeGroups", "material", MaterialGraph::MaterialOutput, "Materials and node groups (*.lumat;*.lunodegroup)\0*.lumat;*.lunodegroup\0" },
			[this] { return m_Material ? m_Material->GetNodeGraph() : nullptr; }, [this] { OnGraphChanged(); });
		m_Editor->Config.OnPreviewNode = [this](NodeGraph& g, ID node, int output) { return PreviewNode(g, node, output); };
		m_Editor->Config.OnTextureSetup = [this](NodeGraph& g, ID node) { return TextureSetup(g, node); };
		m_Editor->Config.OnPrincipledTextureSetup = [this](NodeGraph& g, ID node) { return PrincipledTextureSetup(g, node); };
	}

	// ============================================================================
	// OPEN / CLOSE
	// ============================================================================

	void MaterialGraphPanel::Open(Ref<MaterialAsset> material) {
		if (!material) return;
		if (m_Material && m_Material != material && m_Dirty) Save();

		material->EnsureNodeGraph();

		m_Material = material;
		m_Messages = m_Material->RebuildGraph();
		m_IsOpen = true;
		m_Focus = 3;           // a few frames: other windows opened in the same frame may grab focus
		m_Dirty = false;
		m_Editor->RequestFrameAll();
	}

	void MaterialGraphPanel::Close() {
		if (m_Dirty) Save();
		m_IsOpen = false;
		m_Material.reset();
	}

	void MaterialGraphPanel::Save() {
		if (!m_Material) return;
		if (m_Material->Save()) {
			m_Dirty = false;
			if (m_OnSaved) m_OnSaved(m_Material->GetPath());
		}
		else {
			LNX_LOG_ERROR("Failed to save material {0}", m_Material->GetName());
		}
	}

	void MaterialGraphPanel::OnGraphChanged() {
		m_Messages = m_Material->RebuildGraph();
		m_Material->MarkDirty();
		m_Dirty = true;
	}

	void MaterialGraphPanel::OnUpdate(float deltaTime) {
		(void)deltaTime;
		if (!IsOpen()) return;
		if (m_ShowNodePreviews)
			if (auto graph = m_Material->GetNodeGraph()) m_NodePreviews->Update(m_Editor->ResolveCurrentGraph(*graph));
	}

	// ============================================================================
	// WINDOW
	// ============================================================================

	void MaterialGraphPanel::OnImGuiRender() {
		if (!IsOpen()) return;
		UndoHistory::Get().TrackGraph(m_Material->GetName(), m_Material->GetNodeGraph(), [this, weak = std::weak_ptr<MaterialAsset>(m_Material)] {
			Ref<MaterialAsset> material = weak.lock();
			if (!material) return;
			const auto messages = material->RebuildGraph();
			material->MarkDirty();
			if (material == m_Material) { m_Messages = messages; m_Dirty = true; m_NodePreviews->Invalidate(); }
			else if (!material->GetPath().empty()) material->Save();
		});

		std::string title = "Node Editor - " + m_Material->GetName() + (m_Dirty ? " *" : "") + "###MaterialGraphPanel";
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.8f, vp->WorkSize.y * 0.75f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.1f, vp->WorkPos.y + vp->WorkSize.y * 0.12f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::MaterialEditor);
			if (Shortcuts::Pressed("MaterialEditor.Save")) Save();

			DrawToolbar();

			const float footer = ImGui::GetTextLineHeightWithSpacing() + 6.0f;
			ImGui::BeginChild("##body", ImVec2(0, -footer), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			UI::Layouts::SplitProps split;
			split.ID = "MatGraphSplit";
			split.Ratio = &m_SidebarRatio;
			split.MinLeft = 200.0f;
			split.MinRight = 300.0f;
			UI::Slots slots;
			slots.Named["Left"] = [this] { DrawSidebar(); };
			slots.Named["Right"] = [this] {
				auto graph = m_Material->GetNodeGraph();
				if (graph && m_Editor->Draw(*graph, "Shift+A or right-click to add nodes")) OnGraphChanged();
			};
			UI::Layouts::Split(split, slots);
			ImGui::EndChild();
			m_Library->DrawPopups();

			// Shortcut hints (Blender status bar)
			ImGui::SetCursorPos(ImVec2(10.0f, ImGui::GetCursorPosY() + 3.0f));
			ImGui::TextDisabled("Shift+A Add | G Move | Ctrl+C / Ctrl+V Copy, paste (between materials) | Ctrl+G Group, Tab or double-click enter, Tab exit | Ctrl+RMB drag Cut links | Shift+RMB drag Reroute | Drop node on link: insert | Drop image: Image Texture | Ctrl+Shift+Click Preview | Ctrl+T / Ctrl+Shift+T Textures | F Link | Ctrl+X Dissolve | Alt+RMB Lazy connect | Ctrl+H Hide sockets");
		}
		ImGui::End();
		if (!open) Close();
	}

	void MaterialGraphPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);

		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Editor->RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Library->RequestAppend();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bring node groups from another material or a saved .lunodegroup (any project)");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();

		// Compile status
		auto* runtime = m_Material->GetGraphRuntime();
		const bool shaderError = runtime && runtime->HasShaderError();
		if (!m_Messages.empty() || shaderError) {
			ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.25f, 1.0f), "%s", shaderError ? "Shader error (see console)" : m_Messages.front().c_str());
		}
		else {
			ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "Compiled");
			if (runtime) {
				ImGui::SameLine();
				ImGui::TextDisabled("%d values, %d textures", static_cast<int>(runtime->GetCompiled().Params.size()), static_cast<int>(runtime->GetCompiled().TexturePaths.size()));
			}
		}

		// Node previews toggle (right side, or right after the status when the window is narrow)
		const float right = ImGui::GetWindowContentRegionMax().x;
		const float afterStatus = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 20.0f;
		ImGui::SameLine(std::max(afterStatus, right - 150.0f));
		if (ImGui::Checkbox("Node previews", &m_ShowNodePreviews) && m_ShowNodePreviews) m_NodePreviews->Invalidate();

		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// ============================================================================
	// SIDEBAR: preview + details
	// ============================================================================

	void MaterialGraphPanel::DrawSidebar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
		ImGui::BeginChild("##sidebar", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);

		if (auto graph = m_Material->GetNodeGraph()) DrawDetails(m_Editor->GetCurrentGraph() ? *m_Editor->GetCurrentGraph() : *graph);

		if (!m_Messages.empty()) {
			ImGui::Spacing();
			ImGui::SeparatorText("Messages");
			for (const auto& m : m_Messages) ImGui::TextWrapped("! %s", m.c_str());
		}
		ImGui::EndChild();
		ImGui::PopStyleVar();
	}

	void MaterialGraphPanel::DrawDetails(NodeGraph& graph) {
		auto root = m_Material->GetNodeGraph();
		auto commit = [&] {
			graph.Touch();
			if (root && root.get() != &graph) { root->SyncGroupsDeep(); root->Touch(); }
			OnGraphChanged();
		};

		// ---- Group interface (while editing a group): sockets of the group node ----
		if (m_Editor->IsInsideGroup()) {
			ImGui::SeparatorText("Group Interface");
			static const std::vector<std::pair<const char*, PinType>> types = { { "Float", PinType::Float }, { "Vec3", PinType::Vec3 }, { "Color", PinType::Color }, { "Shader", PinType::Shader } };
			if (UI::GroupInterface(graph, types)) { graph.SyncInterfaceNodes(); commit(); }
			ImGui::Spacing();
		}

		ImGui::SeparatorText("Node");
		Node* node = graph.FindNode(m_Editor->GetSelectedNode());
		if (!node) {
			ImGui::TextDisabled("Select a node to edit it here.");
			ImGui::Spacing();
			ImGui::SeparatorText("Material");
			ImGui::TextDisabled("Nodes: %d   Links: %d", static_cast<int>(graph.GetNodes().size()), static_cast<int>(graph.GetLinks().size()));
			ImGui::TextWrapped("Name a Value or RGB node to change it per entity from scripts (Material.SetParameter).");
			return;
		}

		const NodeTypeInfo* info = graph.GetTypeInfo(node->TypeName);
		if (node->IsGroup()) {
			char buf[64];
			strncpy_s(buf, node->Title.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			if (ImGui::InputText("##groupname", buf, sizeof(buf)) && buf[0]) { node->Title = buf; commit(); }
			ImGui::TextDisabled("Tab: edit the group   Ctrl+Alt+G: ungroup");
			if (ImGui::Button("Open group")) m_Editor->EnterGroup(node->NodeID);
			ImGui::SameLine();
			if (ImGui::Button("Save group...")) m_Library->RequestSave(graph, node->NodeID);
		}
		else ImGui::TextUnformatted(node->Title.c_str());
		if (info && !info->Description.empty()) ImGui::TextDisabled("%s", info->Description.c_str());
		ImGui::Spacing();

		bool changed = false;
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::PushID(static_cast<int>(node->NodeID));
		if (info) {
			for (const auto& e : info->Enums) {
				auto found = node->Properties.find(e.Key);
				const std::string value = (found != node->Properties.end() && !found->second.empty()) ? found->second : (e.Options.empty() ? "" : e.Options[0]);
				ImGui::TextDisabled("%s", e.Key.c_str());
				ImGui::SetNextItemWidth(width);
				if (ImGui::BeginCombo(("##" + e.Key).c_str(), value.c_str())) {
					for (const auto& o : e.Options)
						if (ImGui::Selectable(o.c_str(), o == value)) { node->Properties[e.Key] = o; changed = true; }
					ImGui::EndCombo();
				}
			}
			for (const auto& key : info->Toggles) {
				bool v = node->Properties[key] == "1";
				if (ImGui::Checkbox(key.c_str(), &v)) { node->Properties[key] = v ? "1" : "0"; changed = true; }
			}
			for (const auto& num : info->Numbers) {
				auto it = node->Properties.find(num.Key);
				float v = it != node->Properties.end() ? static_cast<float>(std::atof(it->second.c_str())) : num.Min;
				ImGui::PushID(num.Key.c_str());
				if (UI::ValueSlider("##num", num.Key.c_str(), &v, num.Min, num.Max, width, num.IsInt)) {
					char buf[32];
					if (num.IsInt) snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::round(v)));
					else snprintf(buf, sizeof(buf), "%g", v);
					node->Properties[num.Key] = buf;
					changed = true;
				}
				ImGui::PopID();
			}
		}
		if (node->TypeName == MaterialGraph::ValueNode || node->TypeName == MaterialGraph::FloatNode)
			changed |= UI::ValueSlider("##value", "Value", &node->Value.x, 0.0f, 0.0f, width);
		if (node->TypeName == MaterialGraph::RGBNode || node->TypeName == MaterialGraph::ColorNode) {
			ImGui::SetNextItemWidth(width);
			changed |= ImGui::ColorPicker4("##rgb", glm::value_ptr(node->Value), ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview);
		}

		if (node->TypeName == MaterialGraph::CustomCodeNode) {
			std::string& code = node->Properties["Code"];
			static std::vector<char> s_Buffer;
			s_Buffer.assign(code.begin(), code.end());
			s_Buffer.resize(code.size() + 4096, '\0');
			ImGui::TextDisabled("vec4 f(A, B, C, D, time, uv, pos, normal, view)");
			if (ImGui::InputTextMultiline("##code", s_Buffer.data(), s_Buffer.size(), ImVec2(width, ImGui::GetTextLineHeight() * 14.0f), ImGuiInputTextFlags_AllowTabInput)) code = s_Buffer.data();
			// Compiled when the editing ends (half-written code would only spam errors)
			if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
		}

		for (auto& pin : node->Inputs) {
			if (graph.GetLinkInto(pin.PinID) || pin.HideValue) continue;
			if (info && info->PinVisible && !info->PinVisible(*node, pin)) continue;
			ImGui::PushID(static_cast<int>(pin.PinID));
			switch (pin.Type) {
				case PinType::Float:
					changed |= UI::ValueSlider("##f", pin.DisplayName().c_str(), &pin.DefaultValue.x, pin.Range.x, pin.Range.y, width);
					break;
				case PinType::Color:
				case PinType::Texture:
					ImGui::SetNextItemWidth(width);
					changed |= ImGui::ColorEdit4(pin.DisplayName().c_str(), glm::value_ptr(pin.DefaultValue), ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_Float);
					break;
				case PinType::Vec3:
				case PinType::Vec2:
					ImGui::SetNextItemWidth(width);
					changed |= ImGui::DragFloat3(pin.DisplayName().c_str(), glm::value_ptr(pin.DefaultValue), 0.01f);
					break;
				default:
					break;
			}
			ImGui::PopID();
		}
		ImGui::PopID();
		if (changed) commit();
	}

	// ============================================================================
	// NODE WRANGLER (material hooks)
	// ============================================================================

	namespace {
		std::string Lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

		// Texture Coordinate -> Mapping chain feeding `vectorPin`
		void AddMappingChain(NodeGraph& g, ID vectorPin, glm::vec2 at) {
			Node* tc = g.AddNode(MaterialGraph::TexCoordNode, { at.x - 420.0f, at.y });
			const ID tcID = tc->NodeID;
			Node* mapping = g.AddNode(MaterialGraph::MappingNode, { at.x - 220.0f, at.y });
			const ID mapID = mapping->NodeID;
			g.Connect(g.FindNode(tcID)->FindOutput("UV")->PinID, g.FindNode(mapID)->FindInput("Vector")->PinID);
			g.Connect(g.FindNode(mapID)->FindOutput("Vector")->PinID, vectorPin);
		}

		std::vector<std::string> OpenImagesDialog() {
			return FileDialogs::OpenFiles(
				"Images (*.png;*.jpg;*.jpeg;*.tga;*.bmp)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0",
				"Principled texture setup: select the PBR textures");
		}
	}

	bool MaterialGraphPanel::PreviewNode(NodeGraph& g, ID nodeID, int outputIndex) {
		Node* node = g.FindNode(nodeID);
		Node* output = g.FindNodeByType(MaterialGraph::MaterialOutput);
		if (!node || !output || node == output || node->Outputs.empty()) return false;
		if (node->Properties.count("__viewer")) return false;
		const Pin& out = node->Outputs[static_cast<size_t>(outputIndex) % node->Outputs.size()];
		const ID outPin = out.PinID;
		const ID surface = output->FindInput("Surface")->PinID;

		if (out.Type == Graph::PinType::Shader) {
			// A shader goes straight to the output: the Viewer is not needed any more (Node Wrangler)
			g.Connect(outPin, surface);
			std::vector<ID> viewers;
			for (const auto& n : g.GetNodes()) if (n.Properties.count("__viewer")) viewers.push_back(n.NodeID);
			for (ID v : viewers) g.RemoveNode(v);
		}
		else {
			// Viewer: an Emission shader showing the value (created once, like Node Wrangler)
			Node* viewer = nullptr;
			for (auto& n : g.GetNodes()) if (n.Properties.count("__viewer")) { viewer = &n; break; }
			if (!viewer) {
				const glm::vec2 at = output->Position + glm::vec2(0.0f, 160.0f);
				viewer = g.AddNode(MaterialGraph::EmissionShader, at);
				viewer->Title = "Viewer";
				viewer->Properties["__viewer"] = "1";
			}
			const ID viewerID = viewer->NodeID;
			g.Connect(outPin, g.FindNode(viewerID)->FindInput("Color")->PinID);
			g.Connect(g.FindNode(viewerID)->FindOutput("Emission")->PinID, g.FindNodeByType(MaterialGraph::MaterialOutput)->FindInput("Surface")->PinID);
		}
		OnGraphChanged();
		return true;
	}

	bool MaterialGraphPanel::TextureSetup(NodeGraph& g, ID nodeID) {
		Node* node = g.FindNode(nodeID);
		if (!node) return false;
		const glm::vec2 at = node->Position;

		// Texture node selected: give it Texture Coordinate + Mapping
		if (Pin* vec = node->FindInput("Vector"); vec && !g.GetLinkInto(vec->PinID)) {
			AddMappingChain(g, vec->PinID, at);
			OnGraphChanged();
			return true;
		}
		// Shader / other node: Image Texture (+ mapping) into its first free color input
		ID target = 0;
		for (const auto& in : node->Inputs)
			if (in.Type == Graph::PinType::Color && !g.GetLinkInto(in.PinID)) { target = in.PinID; break; }
		if (!target) return false;
		Node* img = g.AddNode(MaterialGraph::ImageTexture, { at.x - 300.0f, at.y });
		const ID imgID = img->NodeID;
		g.Connect(g.FindNode(imgID)->FindOutput("Color")->PinID, target);
		AddMappingChain(g, g.FindNode(imgID)->FindInput("Vector")->PinID, g.FindNode(imgID)->Position);
		OnGraphChanged();
		return true;
	}

	bool MaterialGraphPanel::PrincipledTextureSetup(NodeGraph& g, ID nodeID) {
		Node* bsdf = g.FindNode(nodeID);
		if (!bsdf || bsdf->TypeName != MaterialGraph::PrincipledBSDF) return false;
		const std::vector<std::string> files = OpenImagesDialog();
		if (files.empty()) return false;

		// Name keywords -> socket (Node Wrangler conventions)
		struct Rule { const char* Socket; std::vector<const char*> Tags; };
		static const std::vector<Rule> rules = {
			{ "Base Color", { "diffuse", "diff", "albedo", "base", "basecolor", "col", "color", "colour" } },
			{ "Normal", { "normal", "nor", "nrm", "nrml", "norm" } },
			{ "Roughness", { "roughness", "rough", "rgh" } },
			{ "Metallic", { "metallic", "metalness", "metal", "mtl" } },
			{ "Ambient Occlusion", { "ao", "ambient", "occlusion" } },
			{ "Specular", { "specularity", "specular", "spec", "spc" } },
			{ "Emission Color", { "emission", "emissive", "emit" } },
			{ "Alpha", { "alpha", "opacity" } },
			{ "Height", { "displacement", "displace", "disp", "dsp", "height", "heightmap", "bump" } },
		};
		auto classify = [&](const std::string& path) -> const char* {
			std::string stem = Lower(std::filesystem::path(path).stem().string());
			for (char& c : stem) if (c == '-' || c == '.' || c == ' ') c = '_';
			std::vector<std::string> tokens;
			size_t start = 0;
			for (size_t i = 0; i <= stem.size(); i++)
				if (i == stem.size() || stem[i] == '_') { if (i > start) tokens.push_back(stem.substr(start, i - start)); start = i + 1; }
			for (const auto& rule : rules)
				for (const auto& t : tokens)
					for (const char* tag : rule.Tags) if (t == tag) return rule.Socket;
			return nullptr;
		};

		const glm::vec2 base = bsdf->Position;
		float y = base.y;
		std::vector<ID> vectorPins;
		for (const auto& file : files) {
			const char* socket = classify(file);
			if (!socket) { LNX_LOG_WARN("Principled setup: could not classify {0}", file); continue; }
			Node* img = g.AddNode(MaterialGraph::ImageTexture, { base.x - 520.0f, y });
			img->Properties["Path"] = file;
			// Node Wrangler: every map lands in its correct color space (only Base Color / Emission stay sRGB)
			img->Properties["Color Space"] = (std::string(socket) == "Base Color" || std::string(socket) == "Emission Color") ? "sRGB" : "Non-Color";
			const ID imgID = img->NodeID;
			vectorPins.push_back(img->FindInput("Vector")->PinID);
			const ID color = g.FindNode(imgID)->FindOutput("Color")->PinID;
			const ID bsdfID = nodeID;   // AddNode may reallocate: never keep Node* across it
			const std::string s = socket;
			if (s == "Normal") {
				Node* nm = g.AddNode(MaterialGraph::NormalMapNode, { base.x - 220.0f, y });
				const ID nmID = nm->NodeID;
				g.Connect(color, g.FindNode(nmID)->FindInput("Color")->PinID);
				g.Connect(g.FindNode(nmID)->FindOutput("Normal")->PinID, g.FindNode(bsdfID)->FindInput("Normal")->PinID);
			}
			else if (s == "Height") {
				Node* bump = g.AddNode(MaterialGraph::BumpNode, { base.x - 220.0f, y });
				const ID bumpID = bump->NodeID;
				g.Connect(color, g.FindNode(bumpID)->FindInput("Height")->PinID);
				if (!g.GetLinkInto(g.FindNode(bsdfID)->FindInput("Normal")->PinID))
					g.Connect(g.FindNode(bumpID)->FindOutput("Normal")->PinID, g.FindNode(bsdfID)->FindInput("Normal")->PinID);
			}
			else if (s == "Alpha") {
				g.Connect(g.FindNode(imgID)->FindOutput("Alpha")->PinID, g.FindNode(bsdfID)->FindInput("Alpha")->PinID);
			}
			else if (Pin* in = g.FindNode(bsdfID)->FindInput(socket)) {
				g.Connect(color, in->PinID);
				if (s == "Emission Color") g.FindNode(bsdfID)->FindInput("Emission Strength")->DefaultValue = glm::vec4(1.0f);
			}
			bsdf = g.FindNode(bsdfID);
			y += 260.0f;
		}
		if (vectorPins.empty()) return false;

		// One shared Texture Coordinate + Mapping for every texture
		Node* tc = g.AddNode(MaterialGraph::TexCoordNode, { base.x - 960.0f, base.y });
		const ID tcID = tc->NodeID;
		Node* mapping = g.AddNode(MaterialGraph::MappingNode, { base.x - 760.0f, base.y });
		const ID mapID = mapping->NodeID;
		g.Connect(g.FindNode(tcID)->FindOutput("UV")->PinID, g.FindNode(mapID)->FindInput("Vector")->PinID);
		for (ID v : vectorPins) g.Connect(g.FindNode(mapID)->FindOutput("Vector")->PinID, v);
		OnGraphChanged();
		return true;
	}

	// ============================================================================
	// NODE BODIES
	// ============================================================================

	Ref<Texture2D> MaterialGraphPanel::GetThumbnail(const std::string& path) {
		if (path.empty()) return nullptr;
		auto& slot = m_Thumbnails[path];
		if (!slot) slot = Texture2D::Create(path);
		return (slot && slot->IsLoaded()) ? slot : nullptr;
	}

	bool MaterialGraphPanel::DrawNodeBody(Node& node) {
		const std::string& t = node.TypeName;
		const float width = ImGui::CalcItemWidth();
		if (t == MaterialGraph::ImageTexture || t == MaterialGraph::TextureNode || t == MaterialGraph::EnvironmentTexture || t == MaterialGraph::ParallaxNode) return DrawImageBody(node);
		if (t == MaterialGraph::ColorRampNode) return UI::RampWidget(node, *m_Editor);
		if (t == MaterialGraph::RGBCurvesNode) return UI::CurveWidget(node, { "C", "R", "G", "B" }, 0.0f, 1.0f);
		if (t == MaterialGraph::VectorCurvesNode) return UI::CurveWidget(node, { "X", "Y", "Z" }, -1.0f, 1.0f);
		if (t == MaterialGraph::FloatCurveNode) return UI::CurveWidget(node, { "V" }, 0.0f, 1.0f);
		if (t == MaterialGraph::NormalNode) return DrawNormalBody(node);
		if (t == MaterialGraph::ValueNode || t == MaterialGraph::FloatNode)
			return UI::ValueSlider("##value", "", &node.Value.x, 0.0f, 0.0f, width);
		if (t == MaterialGraph::RGBNode || t == MaterialGraph::ColorNode) {
			return m_Editor->ColorField(node.NodeID, 0, node.Value, width, 46.0f);
		}
		return false;
	}

	bool MaterialGraphPanel::DrawNormalBody(Node& node) {
		// Direction of the Normal node (Blender draws a sphere widget; here X/Y/Z)
		bool changed = false;
		const float width = ImGui::CalcItemWidth();
		static const char* axes[] = { "X", "Y", "Z" };
		for (int i = 0; i < 3; i++) {
			ImGui::PushID(i);
			changed |= UI::ValueSlider("##dir", axes[i], &node.Value[i], -1.0f, 1.0f, width);
			ImGui::PopID();
		}
		return changed;
	}

	bool MaterialGraphPanel::DrawImageBody(Node& node) {
		bool changed = false;
		std::string& path = node.Properties["Path"];
		const float width = ImGui::CalcItemWidth();
		const float size = 64.0f;

		const ImVec2 p = ImGui::GetCursorScreenPos();
		if (Ref<Texture2D> thumb = GetThumbnail(path))
			ImGui::Image((ImTextureID)(intptr_t)thumb->GetRendererID(), ImVec2(size, size), ImVec2(0, 1), ImVec2(1, 0));
		else {
			ImGui::InvisibleButton("##drop", ImVec2(size, size));
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), IM_COL32(40, 40, 40, 255), 4.0f);
			dl->AddRect(p, ImVec2(p.x + size, p.y + size), IM_COL32(90, 90, 90, 255), 4.0f);
			dl->AddText(ImVec2(p.x + 12, p.y + size * 0.5f - 7), IM_COL32(150, 150, 150, 255), "Drop");
		}
		// Drag a texture from the Content Browser onto the node
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				std::string ext = data->Extension;
				if (!data->IsDirectory && (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".hdr" || ext == ".bmp")) {
					path = data->FilePath;
					changed = true;
				}
			}
			ImGui::EndDragDropTarget();
		}

		ImGui::SetCursorScreenPos(ImVec2(p.x + size + 8.0f, p.y));
		ImGui::BeginGroup();
		std::string name = path.empty() ? std::string("No image") : std::filesystem::path(path).filename().string();
		const size_t maxChars = static_cast<size_t>(std::max(6.0f, (width - size - 8.0f) / 7.0f));
		if (name.size() > maxChars) name = name.substr(0, maxChars - 3) + "...";
		ImGui::TextUnformatted(name.c_str());
		if (ImGui::Button("Open")) {
			std::string file = FileDialogs::OpenFile("Images (*.png;*.jpg;*.tga;*.bmp)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0");
			if (!file.empty()) { path = file; changed = true; }
		}
		if (!path.empty()) {
			ImGui::SameLine();
			if (ImGui::Button("X")) { path.clear(); changed = true; }
		}
		ImGui::EndGroup();
		ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + size + 4.0f));

		// New image: data maps (normal, roughness, ORM...) default to Non-Color, colors to sRGB
		if (changed && !path.empty()) node.Properties["Color Space"] = MaterialGraph::GuessColorSpace(path);
		else if (!path.empty() && !node.Properties.count("Color Space")) node.Properties["Color Space"] = MaterialGraph::GuessColorSpace(path);

		if (auto proj = node.Properties.find("Projection"); proj != node.Properties.end() && proj->second == "Box")
			changed |= UI::ValueSlider("##blend", "Blend", &node.Value.x, 0.0f, 1.0f, width);
		ImGui::Dummy(ImVec2(width, 0.0f));
		return changed;
	}

} // namespace Lunex
