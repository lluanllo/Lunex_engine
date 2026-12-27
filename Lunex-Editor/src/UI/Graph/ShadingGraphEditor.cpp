#include "stpch.h"
#include "ShadingGraphEditor.h"
#include "UI/Icons/Icons.h"

#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Assets/Materials/MaterialExpressionNodes.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/ContentBrowser/AssetFileOperations.h"
#include "Renderer/Style/ShaderFiles.h"
#include "UI/Controls/PropertyFields.h"
#include "Renderer/Texture.h"
#include "Renderer/Textures/TextureLibrary.h"
#include "Utils/PlatformUtils.h"
#include "Log/Log.h"

#include "UI/UICore.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Graph/NodeWidgets.h"
#include "UI/Lunexi/Component.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>

namespace Lunex::UI {

	using namespace Graph;

	namespace {
		std::string LowerExtension(const std::string& extension) {
			std::string ext = extension;
			for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return ext;
		}
		bool IsImage(const std::string& ext) { return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".hdr" || ext == ".bmp" || ext == ".exr"; }
		bool IsHDRI(const std::string& ext) { return ext == ".hdr" || ext == ".exr"; }
	}

	ShadingGraphEditor::ShadingGraphEditor(Config config) : m_Config(std::move(config)) {
		GraphWorkspace::Config workspace;
		workspace.EditorID = m_Config.EditorID;
		workspace.RootName = m_Config.RootName;
		workspace.DocumentName = m_Config.DocumentName;
		workspace.OutputType = m_Config.OutputType;
		workspace.LibraryFilter = "Materials and node groups (*.lumat;*.lunodegroup)\0*.lumat;*.lunodegroup\0";
		workspace.Tip = m_Config.Tip;
		workspace.Hints = "Shift+A Add | G Move | Ctrl+C / Ctrl+V Copy, paste (between graphs) | Ctrl+G Group, Tab or double-click enter, Tab exit | Ctrl+RMB drag Cut links | "
			"Shift+RMB drag Reroute | Drop node on link: insert | Drop image: Image Texture | Ctrl+Shift+Click Preview | Ctrl+T / Ctrl+Shift+T Textures | F Link | "
			"Ctrl+X Dissolve | Alt+RMB Lazy connect | Ctrl+H Hide sockets";
		workspace.InterfaceTypes = { { "Float", PinType::Float }, { "Vec3", PinType::Vec3 }, { "Color", PinType::Color }, { "Shader", PinType::Shader } };
		workspace.Root = m_Config.Root;
		workspace.OnChanged = m_Config.OnChanged;
		workspace.DrawNodeDetails = [this](Node& node, float width) { return DrawNodeDetails(node, width); };
		m_Workspace = std::make_unique<GraphWorkspace>(std::move(workspace));

		NodeGraphConfig& canvas = Editor().Config;
		canvas.DrawNodeBody = [this](Node& node) { return DrawNodeBody(node); };
		canvas.GetNodePreview = [this](Node& node, ImTextureID& texture, ImVec2& uv0, ImVec2& uv1) { return NodePreview(node, texture, uv0, uv1); };
		canvas.OnCanvasDrop = [this](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) { return CanvasDrop(g, payload, at); };
		canvas.OnPreviewNode = [this](NodeGraph& g, ID node, int output) { return PreviewNode(g, node, output); };
		canvas.OnTextureSetup = [this](NodeGraph& g, ID node) { return TextureSetup(g, node); };
		canvas.OnPrincipledTextureSetup = [this](NodeGraph& g, ID node) { return PrincipledTextureSetup(g, node); };
		m_Previews = std::make_unique<MaterialGraph::NodePreviewRenderer>(128);
	}

	ShadingGraphEditor::~ShadingGraphEditor() = default;

	void ShadingGraphEditor::UpdatePreviews() {
		if (!m_ShowPreviews) return;
		if (auto root = m_Workspace->Root()) m_Previews->Update(Editor().ResolveCurrentGraph(*root));
	}

	bool ShadingGraphEditor::DrawPreviewToggle() {
		if (!UI::Checkbox("Node previews", &m_ShowPreviews)) return false;
		if (m_ShowPreviews) m_Previews->Invalidate();
		return true;
	}

	bool ShadingGraphEditor::NodePreview(Node& node, ImTextureID& texture, ImVec2& uv0, ImVec2& uv1) {
		if (!m_ShowPreviews) return false;
		// Like Blender's node previews: textures, colors, vectors, converters (not shaders / constants)
		const std::string& t = node.TypeName;
		if (t == MaterialGraph::ValueNode || t == MaterialGraph::RGBNode || t == MaterialGraph::TimeNode || t == WorldNodes::RGB ||
			t == MaterialGraph::FloatNode || t == MaterialGraph::ColorNode || node.IsGroup() || node.IsReroute() ||
			t == GroupInputType || t == GroupOutputType) return false;
		auto root = m_Workspace->Root();
		if (const NodeTypeInfo* info = root ? root->GetTypeInfo(t) : nullptr; info && (info->Category == "Shader" || info->Category == "Output")) return false;
		uint32_t tex = 0;
		glm::vec2 a, b;
		if (!m_Previews->GetTile(node.NodeID, tex, a, b)) return false;
		texture = (ImTextureID)(intptr_t)tex;
		uv0 = ImVec2(a.x, a.y);
		uv1 = ImVec2(b.x, b.y);
		return true;
	}

	// An image from the Content Browser: Image Texture with it (an HDRI in a World: Environment Texture); a saved group: appended
	bool ShadingGraphEditor::CanvasDrop(NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
		const auto* data = static_cast<const ContentBrowserPayload*>(payload.Data);
		const std::string ext = LowerExtension(data->Extension);
		if (!data->IsDirectory && ext == ".lunodegroup") return Library().AppendFile(g, data->FilePath, at);
		if (!data->IsDirectory && ext == ".lushader") {
			Node* n = g.AddNode(MaterialGraph::ShaderFileNode, at);
			if (!n) return false;
			n->Properties["Path"] = StoredAssetPath(data->FilePath);
			g.SyncSockets(*n);
			return true;
		}
		if (data->IsDirectory || !IsImage(ext)) return false;
		if (IsHDRI(ext) && g.GetTypeInfo(WorldNodes::EnvironmentTexture)) {
			Node* env = g.AddNode(WorldNodes::EnvironmentTexture, at);
			if (env) env->Properties[WorldNodes::ImageProperty] = data->FilePath;
			return env != nullptr;
		}
		Node* img = g.AddNode(MaterialGraph::ImageTexture, at);
		if (!img) return false;
		img->Properties["Path"] = data->FilePath;
		img->Properties["Color Space"] = MaterialGraph::GuessColorSpace(data->FilePath);
		return true;
	}

	// ============================================================================
	// DETAILS
	// ============================================================================

	// The shading constants and the Custom Code node (the workspace draws options and sockets)
	bool ShadingGraphEditor::DrawNodeDetails(Node& node, float width) {
		bool changed = false;
		if (node.TypeName == MaterialGraph::ValueNode || node.TypeName == MaterialGraph::FloatNode)
			changed |= ValueSlider("##value", "Value", &node.Value.x, 0.0f, 0.0f, width);
		if (node.TypeName == MaterialGraph::RGBNode || node.TypeName == MaterialGraph::ColorNode || node.TypeName == WorldNodes::RGB) {
			ImGui::SetNextItemWidth(width);
			changed |= ImGui::ColorPicker4("##rgb", glm::value_ptr(node.Value), ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview);
		}
		if (node.TypeName == MaterialGraph::CustomCodeNode) {
			std::string& code = node.Properties["Code"];
			static std::vector<char> s_Buffer;
			s_Buffer.assign(code.begin(), code.end());
			s_Buffer.resize(code.size() + 4096, '\0');
			ImGui::TextDisabled("vec4 f(A, B, C, D, time, uv, pos, normal, view)");
			if (ImGui::InputTextMultiline("##code", s_Buffer.data(), s_Buffer.size(), ImVec2(width, ImGui::GetTextLineHeight() * 14.0f), ImGuiInputTextFlags_AllowTabInput)) code = s_Buffer.data();
			// Compiled when the editing ends (half-written code would only spam errors)
			if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
		}
		return changed;
	}

	// ============================================================================
	// NODE WRANGLER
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

	bool ShadingGraphEditor::PreviewNode(NodeGraph& g, ID nodeID, int outputIndex) {
		Node* node = g.FindNode(nodeID);
		Node* output = g.FindNodeByType(m_Config.OutputType);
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
			g.Connect(g.FindNode(viewerID)->FindOutput("Emission")->PinID, g.FindNodeByType(m_Config.OutputType)->FindInput("Surface")->PinID);
		}
		Changed();
		return true;
	}

	bool ShadingGraphEditor::TextureSetup(NodeGraph& g, ID nodeID) {
		Node* node = g.FindNode(nodeID);
		if (!node) return false;
		const glm::vec2 at = node->Position;

		// Texture node selected: give it Texture Coordinate + Mapping
		if (Pin* vec = node->FindInput("Vector"); vec && !g.GetLinkInto(vec->PinID)) {
			AddMappingChain(g, vec->PinID, at);
			Changed();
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
		Changed();
		return true;
	}

	bool ShadingGraphEditor::PrincipledTextureSetup(NodeGraph& g, ID nodeID) {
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
		Changed();
		return true;
	}

	// ============================================================================
	// NODE BODIES
	// ============================================================================

	Ref<Texture2D> ShadingGraphEditor::GetThumbnail(const std::string& path) {
		if (path.empty()) return nullptr;
		auto& slot = m_Thumbnails[path];
		if (!slot) slot = TextureLibrary::Load(path);
		return (slot && slot->IsLoaded()) ? slot : nullptr;
	}

	bool ShadingGraphEditor::DrawNodeBody(Node& node) {
		const std::string& t = node.TypeName;
		const float width = ImGui::CalcItemWidth();
		if (t == MaterialGraph::ImageTexture || t == MaterialGraph::TextureNode || t == MaterialGraph::EnvironmentTexture || t == MaterialGraph::ParallaxNode) return DrawImageBody(node);
		if (t == MaterialGraph::ShaderFileNode) return DrawShaderFileBody(node);
		if (t == MaterialGraph::ColorRampNode) return RampWidget(node, Editor());
		if (t == MaterialGraph::RGBCurvesNode) return CurveWidget(node, { "C", "R", "G", "B" }, 0.0f, 1.0f);
		if (t == MaterialGraph::VectorCurvesNode) return CurveWidget(node, { "X", "Y", "Z" }, -1.0f, 1.0f);
		if (t == MaterialGraph::FloatCurveNode) return CurveWidget(node, { "V" }, 0.0f, 1.0f);
		if (t == MaterialGraph::NormalNode) return DrawNormalBody(node);
		if (t == MaterialGraph::ValueNode || t == MaterialGraph::FloatNode)
			return ValueSlider("##value", "", &node.Value.x, 0.0f, 0.0f, width);
		if (t == WorldNodes::EnvironmentTexture) return DrawEnvironmentBody(node);
		if (t == MaterialGraph::RGBNode || t == MaterialGraph::ColorNode || t == WorldNodes::RGB) {
			return Editor().ColorField(node.NodeID, 0, node.Value, width, 46.0f);
		}
		return false;
	}

	bool ShadingGraphEditor::DrawNormalBody(Node& node) {
		// Direction of the Normal node (Blender draws a sphere widget; here X/Y/Z)
		bool changed = false;
		const float width = ImGui::CalcItemWidth();
		static const char* axes[] = { "X", "Y", "Z" };
		for (int i = 0; i < 3; i++) {
			ImGui::PushID(i);
			changed |= ValueSlider("##dir", axes[i], &node.Value[i], -1.0f, 1.0f, width);
			ImGui::PopID();
		}
		return changed;
	}

	// The file, what is wrong in it and its images; its values are the sockets
	bool ShadingGraphEditor::DrawShaderFileBody(Node& node) {
		bool changed = false;
		const float width = ImGui::CalcItemWidth();
		std::string& path = node.Properties["Path"];
		const auto field = [&](const char* id, std::string& value, const std::string& shown, std::initializer_list<const char*> extensions) {
			ImGui::PushID(id);
			const bool picked = ImGui::Button(FitText(shown, width - 8.0f).c_str(), ImVec2(width, 0.0f));
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", value.empty() ? "Click to choose, or drop it here from the Content Browser" : value.c_str());
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					const std::string ext = LowerExtension(data->Extension);
					if (!data->IsDirectory && std::any_of(extensions.begin(), extensions.end(), [&](const char* e) { return ext == e; })) { value = StoredAssetPath(data->FilePath); changed = true; }
				}
				ImGui::EndDragDropTarget();
			}
			if (picked) ImGui::OpenPopup("PickAsset");
			changed |= PickAsset(extensions, value);
			ImGui::PopID();
		};
		field("file", path, path.empty() ? std::string("Choose a shader...") : std::filesystem::path(path).stem().string(), { ".lushader" });
		const Ref<ShaderFile> file = ShaderFiles::Get(path);
		if (file) {
			if (ImGui::Button("Edit Code", ImVec2(width, 0.0f))) AssetFiles::OpenCode(file->Path(), file->Errors().empty() ? 0 : file->Errors().front().Line);
			std::string wrong;
			if (!file->Errors().empty()) wrong = (file->Errors().front().Line > 0 ? "Line " + std::to_string(file->Errors().front().Line) + ": " : std::string()) + file->Errors().front().Text;
			else if (file->Good()->Kind != ShaderKind::Surface) wrong = "It is not a surface shader: it has to start by \"shader surface;\"";
			if (!wrong.empty()) {
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
				ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", wrong.c_str());
				ImGui::PopTextWrapPos();
			}
			if (const auto code = file->Last())
				for (const ShaderValue& v : code->Values)
					if (v.Kind == ShaderValue::Type::Texture) {
						// (the property is only made when there is an image: drawing must not change the node)
						const auto it = node.Properties.find("Image " + v.Name);
						std::string image = it != node.Properties.end() ? it->second : std::string();
						const std::string before = image;
						field(v.Name.c_str(), image, v.Name + ": " + (image.empty() ? std::string("choose...") : std::filesystem::path(image).filename().string()), { ".png", ".jpg", ".jpeg", ".tga", ".bmp" });
						if (image != before) node.Properties["Image " + v.Name] = image;
					}
		}
		ImGui::Dummy(ImVec2(width, 0.0f));
		return changed;
	}

	bool ShadingGraphEditor::DrawImageBody(Node& node) {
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
			if (UI::RemoveButton()) { path.clear(); changed = true; }
		}
		ImGui::EndGroup();
		ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + size + 4.0f));

		// New image: data maps (normal, roughness, ORM...) default to Non-Color, colors to sRGB
		if (changed && !path.empty()) node.Properties["Color Space"] = MaterialGraph::GuessColorSpace(path);
		else if (!path.empty() && !node.Properties.count("Color Space")) node.Properties["Color Space"] = MaterialGraph::GuessColorSpace(path);

		if (auto proj = node.Properties.find("Projection"); proj != node.Properties.end() && proj->second == "Box")
			changed |= ValueSlider("##blend", "Blend", &node.Value.x, 0.0f, 1.0f, width);
		ImGui::Dummy(ImVec2(width, 0.0f));
		return changed;
	}

	bool ShadingGraphEditor::DrawEnvironmentBody(Node& node) {
		bool changed = false;
		std::string& image = node.Properties[WorldNodes::ImageProperty];
		const float width = ImGui::CalcItemWidth();
		const std::string name = image.empty() ? std::string("Drop an HDRI") : std::filesystem::path(image).filename().string();

		ImGui::Button(FitText(name, width - 8.0f).c_str(), ImVec2(width, 0.0f));
		if (ImGui::IsItemHovered() && !image.empty()) ImGui::SetTooltip("%s", image.c_str());
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				if (!data->IsDirectory && IsImage(LowerExtension(data->Extension))) { image = data->FilePath; changed = true; }
			}
			ImGui::EndDragDropTarget();
		}
		if (ImGui::Button("Open...", ImVec2(width, 0.0f))) {
			const std::string file = FileDialogs::OpenFile("HDR images (*.hdr;*.exr)\0*.hdr;*.exr\0Images (*.png;*.jpg;*.tga;*.bmp)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0");
			if (!file.empty()) { image = file; changed = true; }
		}
		return changed;
	}

}
