#include "stpch.h"
#include "BlueprintEditorPanel.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "../Editor/Undo/UndoHistory.h"

#include "Audio/AudioAsset.h"
#include "Project/Project.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Log/Log.h"

#include "../UI/UICore.h"
#include "../UI/Lunexi/Component.h"
#include "../UI/Graph/NodeWidgets.h"
#include "ImGui/ImGuiLayer.h"

#include <imgui.h>

#include <chrono>
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace Lunex {

	using namespace Graph;

	namespace {
		double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

		// Assets are stored relative to the project
		std::string Relative(const std::string& path) { return AudioAsset::MakeRelative(path); }

		const char* kVariablePayload = "BLUEPRINT_VARIABLE";
		const char* kVariableTypes[] = { "Float", "Int", "Bool", "Vector", "Color", "String", "Entity" };
	}

	BlueprintEditorPanel::BlueprintEditorPanel() {
		m_Editor = std::make_unique<UI::NodeGraphEditor>("BlueprintEditor");
		m_Editor->Config.EnableGroups = true;
		m_Editor->Config.RootName = "Blueprint";
		m_Library = std::make_unique<UI::NodeGroupLibrary>(*m_Editor,
			UI::NodeGroupLibrary::Config{ "BlueprintGroups", "blueprint", "", "Blueprints and node groups (*.lublueprint;*.lunodegroup)\0*.lublueprint;*.lunodegroup\0" },
			[this] { return m_Asset ? m_Asset->Graph : nullptr; }, [this] { m_Dirty = true; });

		m_Editor->Config.DrawNodeBody = [this](Node& node) {
			if (node.TypeName == "BP.ColorRamp") return UI::RampWidget(node, *m_Editor);
			if (node.TypeName == "BP.FloatCurve") return UI::CurveWidget(node, { "V" }, 0.0f, 1.0f);
			return false;
		};
		// Ctrl+Shift+Click: watch the values of a node while the game runs
		m_Editor->Config.OnPreviewNode = [](NodeGraph& g, ID node, int) {
			Node* n = g.FindNode(node);
			if (!n) return false;
			std::string& watch = n->Properties["__watch"];
			watch = watch == "1" ? "0" : "1";
			return true;
		};

		// ---- Live view of the running game ----
		m_Editor->Config.GetNodeActivity = [this](const Node& n) {
			if (!m_Live) return 0.0f;
			auto it = m_Live->RunTimes.find(n.NodeID);
			return it == m_Live->RunTimes.end() ? 0.0f : std::max(0.0f, 1.0f - static_cast<float>(Now() - it->second) / 0.6f);
		};
		m_Editor->Config.GetLinkActivity = [this](const Link& l) {
			if (!m_Live) return 0.0f;
			auto it = m_Live->FlowTimes.find(l.FromPin);
			return it == m_Live->FlowTimes.end() ? 0.0f : std::max(0.0f, 1.0f - static_cast<float>(Now() - it->second) / 0.6f);
		};
		m_Editor->Config.GetNodeBadge = [this](const Node& n, std::string& text) {
			auto watch = n.Properties.find("__watch");
			const bool watched = watch != n.Properties.end() && watch->second == "1";
			if (!watched && !m_ShowValues) return false;
			if (!m_Live) { if (watched) text = "watch"; return watched; }
			for (const Pin& p : n.Outputs) {
				if (p.Type == PinType::Flow) continue;
				auto v = m_Live->Outputs.find(p.PinID);
				if (v == m_Live->Outputs.end()) continue;
				const NodeTypeInfo* info = m_Asset && m_Asset->Graph ? m_Asset->Graph->GetTypeInfo(n.TypeName) : nullptr;
				if (info && info->PinVisible && !info->PinVisible(n, p)) continue;
				if (!text.empty()) text += "\n";
				text += p.DisplayName() + ": " + Blueprint::FormatValue(p.Type, v->second, m_Scene.get());
			}
			return !text.empty();
		};

		// ---- Things dropped on the canvas become nodes ----
		m_Editor->Config.CanvasDropPayloads = { "CONTENT_BROWSER_ITEM", "ENTITY_NODE", kVariablePayload };
		m_Editor->Config.OnCanvasDrop = [this](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
			if (payload.IsDataType("ENTITY_NODE")) {
				Entity e = *static_cast<const Entity*>(payload.Data);
				if (!e) return false;
				Node* n = g.AddNode("BP.FindEntity", at);
				if (n) n->FindInput("Name")->StringValue = e.GetComponent<TagComponent>().Tag;
				return n != nullptr;
			}
			if (payload.IsDataType(kVariablePayload)) {
				const int index = *static_cast<const int*>(payload.Data);
				if (index < 0 || index >= static_cast<int>(m_Asset->Variables.size())) return false;
				// Alt: Set
				Node* n = g.AddNode(ImGui::GetIO().KeyAlt ? "BP.SetVariable" : "BP.GetVariable", at);
				if (!n) return false;
				n->Properties["Name"] = m_Asset->Variables[index].Name;
				n->Properties["Type"] = m_Asset->Variables[index].Type;
				return true;
			}
			const auto* data = static_cast<const ContentBrowserPayload*>(payload.Data);
			if (data->IsDirectory) return false;
			std::string ext = data->Extension;
			for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			if (ext == ".lunodegroup") return m_Library->AppendFile(g, data->FilePath, at);
			const char* type = nullptr;
			const char* input = nullptr;
			if (ext == ".luprefab") { type = "BP.SpawnPrefab"; input = "Prefab"; }
			else if (ext == ".lunex") { type = "BP.LoadScene"; input = "Scene"; }
			else if (ext == ".lumat") { type = "BP.SetMaterial"; input = "Material"; }
			else if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) { type = "BP.PlaySound"; input = "Sound"; }
			Node* n = type ? g.AddNode(type, at) : nullptr;
			if (n) n->FindInput(input)->StringValue = Relative(data->FilePath);
			return n != nullptr;
		};
		s_Instance = this;
	}

	BlueprintEditorPanel::~BlueprintEditorPanel() {
		if (s_Instance == this) s_Instance = nullptr;
	}

	std::filesystem::path BlueprintEditorPanel::CreateForEntity(const std::string& entityName) {
		std::filesystem::path dir = Project::GetActive() ? Project::GetActiveAssetDirectory() / "Blueprints" : std::filesystem::path("Blueprints");
		std::string base = entityName.empty() ? "Blueprint" : entityName;
		for (char& c : base) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
		std::filesystem::path path = dir / (base + ".lublueprint");
		for (int i = 1; std::filesystem::exists(path); i++) path = dir / (base + "_" + std::to_string(i) + ".lublueprint");
		Blueprint::BlueprintAsset::CreateNew(path);
		LNX_LOG_INFO("Blueprint created: {0}", path.string());
		return path;
	}

	void BlueprintEditorPanel::Open(const std::filesystem::path& path) {
		if (m_Asset && m_Dirty) Save();
		m_Asset = Blueprint::BlueprintAsset::Load(path);
		if (!m_Asset) return;
		if (Project::GetActive()) m_Library->SetProjectAssets(Project::GetActiveAssetDirectory());
		m_Editor->ExitAllGroups();
		m_Open = true;
		m_Dirty = false;
		m_Focus = 3;
		m_LiveOwner = 0;
		m_Editor->RequestFrameAll();
	}

	void BlueprintEditorPanel::Save() {
		if (!m_Asset) return;
		if (m_Asset->Save()) m_Dirty = false;
		else LNX_LOG_ERROR("Failed to save blueprint {0}", m_Asset->Path.string());
	}

	void BlueprintEditorPanel::OnImGuiRender() {
		m_Live = nullptr;
		if (!m_Open || !m_Asset || !m_Asset->Graph) return;
		UndoHistory::Get().TrackGraph(m_Asset->Name, m_Asset->Graph, [this] { m_Dirty = true; });

		const std::string title = "Blueprint - " + m_Asset->Name + (m_Dirty ? " *" : "") + "###BlueprintEditor";
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.8f, vp->WorkSize.y * 0.75f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.1f, vp->WorkPos.y + vp->WorkSize.y * 0.12f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::BlueprintEditor);
			if (Shortcuts::Pressed("BlueprintEditor.Save")) Save();

			DrawToolbar();

			const float footer = ImGui::GetTextLineHeightWithSpacing() + 6.0f;
			ImGui::BeginChild("##bpbody", ImVec2(0, -footer), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			UI::Layouts::SplitProps split;
			split.ID = "BlueprintSplit";
			split.Ratio = &m_SidebarRatio;
			split.MinLeft = 200.0f;
			split.MinRight = 300.0f;
			UI::Slots slots;
			slots.Named["Left"] = [this] { DrawSidebar(m_Editor->ResolveCurrentGraph(*m_Asset->Graph)); };
			slots.Named["Right"] = [this] {
				if (m_Editor->Draw(*m_Asset->Graph, "Shift+A or right-click to add nodes. Start from On Start / On Update.")) m_Dirty = true;
			};
			UI::Layouts::Split(split, slots);
			ImGui::EndChild();
			m_Library->DrawPopups();

			ImGui::SetCursorPos(ImVec2(10.0f, ImGui::GetCursorPosY() + 3.0f));
			ImGui::TextDisabled("Shift+A Add | G Move | Ctrl+C / Ctrl+V Copy, paste (between blueprints) | Ctrl+G Group, Tab or double-click enter, Tab exit | Ctrl+RMB drag Cut links | Shift+RMB drag Reroute | Drop node on link: insert | Drop assets and entities: nodes | Ctrl+Shift+Click Watch | F Link | Ctrl+X Dissolve | Alt+RMB Lazy connect | Ctrl+H Hide sockets");
		}
		ImGui::End();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void BlueprintEditorPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##bptoolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Editor->RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Library->RequestAppend();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bring node groups from another blueprint or a saved .lunodegroup");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();

		// Entities running it: pick which one to look at
		const auto running = Blueprint::Instance::FindRunning(m_Asset->Path);
		if (running.empty()) ImGui::TextDisabled("%s", m_Asset->Path.filename().string().c_str());
		else {
			m_Live = running[0];
			for (auto* i : running) if (i->GetOwner() == m_LiveOwner) m_Live = i;
			m_LiveOwner = m_Live->GetOwner();
			auto nameOf = [&](Blueprint::Instance* i) {
				Entity e = m_Scene ? m_Scene->GetEntityByUUID(UUID(i->GetOwner())) : Entity{};
				return e ? e.GetName() : std::to_string(i->GetOwner());
			};
			ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "Running");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(200.0f);
			if (ImGui::BeginCombo("##live", nameOf(m_Live).c_str())) {
				for (auto* i : running) {
					ImGui::PushID(i);
					if (ImGui::Selectable(nameOf(i).c_str(), i == m_Live)) { m_LiveOwner = i->GetOwner(); m_Live = i; }
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
		}
		const float right = ImGui::GetWindowContentRegionMax().x;
		ImGui::SameLine(std::max(ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 20.0f, right - 130.0f));
		ImGui::Checkbox("Show values", &m_ShowValues);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Values of every node above it while the game runs");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void BlueprintEditorPanel::DrawSidebar(NodeGraph& graph) {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
		ImGui::BeginChild("##bpside", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
		auto commit = [&] { graph.Touch(); m_Asset->Graph->SyncGroupsDeep(); m_Asset->Graph->Touch(); m_Dirty = true; };

		if (m_Editor->IsInsideGroup()) {
			ImGui::SeparatorText("Group Interface");
			static const std::vector<std::pair<const char*, PinType>> types = { { "Execution", PinType::Flow }, { "Float", PinType::Float }, { "Int", PinType::Int }, { "Bool", PinType::Bool }, { "Vector", PinType::Vec3 },
				{ "Color", PinType::Color }, { "Text", PinType::String }, { "Entity", PinType::Entity } };
			if (UI::GroupInterface(graph, types)) { graph.SyncInterfaceNodes(); commit(); }
			ImGui::Spacing();
		}

		ImGui::SeparatorText("Node");
		if (Node* node = graph.FindNode(m_Editor->GetSelectedNode())) {
			const NodeTypeInfo* info = graph.GetTypeInfo(node->TypeName);
			if (node->IsGroup()) {
				char buf[64];
				strncpy_s(buf, node->Title.c_str(), sizeof(buf) - 1);
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
				if (ImGui::InputText("##groupname", buf, sizeof(buf)) && buf[0]) { node->Title = buf; commit(); }
				if (ImGui::Button("Open group")) m_Editor->EnterGroup(node->NodeID);
				ImGui::SameLine();
				if (ImGui::Button("Save group...")) m_Library->RequestSave(graph, node->NodeID);
			}
			else ImGui::TextUnformatted(node->Title.c_str());
			if (info) {
				ImGui::TextDisabled("%s", info->Category.c_str());
				if (!info->Description.empty()) ImGui::TextWrapped("%s", info->Description.c_str());
			}
			// Name of the variable: pick one of the declared
			if (auto it = node->Properties.find("Name"); it != node->Properties.end() && node->TypeName.find("Variable") != std::string::npos && !m_Asset->Variables.empty()) {
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::BeginCombo("##var", it->second.c_str())) {
					for (const auto& v : m_Asset->Variables)
						if (ImGui::Selectable(v.Name.c_str(), v.Name == it->second)) { it->second = v.Name; if (node->Properties.count("Type")) node->Properties["Type"] = v.Type; commit(); break; }
					ImGui::EndCombo();
				}
			}
			bool watch = node->Properties.count("__watch") && node->Properties["__watch"] == "1";
			if (ImGui::Checkbox("Watch values", &watch)) { node->Properties["__watch"] = watch ? "1" : "0"; commit(); }
			if (m_Live) {
				for (const Pin& p : node->Outputs) {
					if (p.Type == PinType::Flow) continue;
					auto v = m_Live->Outputs.find(p.PinID);
					if (v != m_Live->Outputs.end()) ImGui::BulletText("%s = %s", p.DisplayName().c_str(), Blueprint::FormatValue(p.Type, v->second, m_Scene.get()).c_str());
				}
			}
		}
		else ImGui::TextDisabled("Select a node to edit it here.");

		// ---- Variables ----
		ImGui::Spacing();
		ImGui::SeparatorText("Variables");
		int remove = -1;
		for (int i = 0; i < static_cast<int>(m_Asset->Variables.size()); i++) {
			auto& v = m_Asset->Variables[i];
			ImGui::PushID(i);
			const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight();
			// Handle: drag it to the canvas
			ImGui::Button("::", ImVec2(h, h));
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag to the canvas: Get (Alt: Set)");
			if (ImGui::BeginDragDropSource()) {
				ImGui::SetDragDropPayload(kVariablePayload, &i, sizeof(i));
				ImGui::TextUnformatted(v.Name.c_str());
				ImGui::EndDragDropSource();
			}
			ImGui::SameLine(0.0f, 4.0f);
			char buf[64];
			strncpy_s(buf, v.Name.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(w - 2.0f * h - 92.0f);
			if (ImGui::InputText("##name", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue) && buf[0]) {
				// The nodes that use it follow
				std::function<void(NodeGraph&)> rename = [&](NodeGraph& g) {
					for (auto& n : g.GetNodes()) {
						if (n.TypeName.find("Variable") != std::string::npos || n.TypeName == "BP.Increment") if (auto it = n.Properties.find("Name"); it != n.Properties.end() && it->second == v.Name) it->second = buf;
						if (n.Subgraph) rename(*n.Subgraph);
					}
				};
				rename(*m_Asset->Graph);
				v.Name = buf;
				commit();
			}
			ImGui::SameLine(0.0f, 4.0f);
			ImGui::SetNextItemWidth(84.0f);
			if (ImGui::BeginCombo("##type", v.Type.c_str())) {
				for (const char* t : kVariableTypes) if (ImGui::Selectable(t, v.Type == t)) { v.Type = t; v.Default.clear(); m_Dirty = true; }
				ImGui::EndCombo();
			}
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Button("x", ImVec2(h, h))) remove = i;
			ImGui::SetNextItemWidth(w - 92.0f);
			if (UI::VariableField("##default", v.Type, v.Default)) m_Dirty = true;
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Checkbox("Exposed", &v.Exposed)) m_Dirty = true;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Editable per entity in the Properties panel");
			if (m_Live) {
				auto it = m_Live->Variables.find(v.Name);
				const PinType t = v.Type == "Vector" ? PinType::Vec3 : v.Type == "Color" ? PinType::Color : v.Type == "String" ? PinType::String : v.Type == "Entity" ? PinType::Entity : v.Type == "Bool" ? PinType::Bool : PinType::Float;
				if (it != m_Live->Variables.end()) ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "now %s", Blueprint::FormatValue(t, it->second, m_Scene.get()).c_str());
			}
			ImGui::PopID();
			ImGui::Spacing();
		}
		if (remove >= 0) { m_Asset->Variables.erase(m_Asset->Variables.begin() + remove); m_Dirty = true; }
		if (ImGui::Button("+ Variable")) {
			Blueprint::Variable v;
			v.Name = "Variable";
			auto taken = [&](const std::string& name) { for (const auto& o : m_Asset->Variables) if (o.Name == name) return true; return false; };
			for (int i = 1; taken(v.Name); i++) v.Name = "Variable" + std::to_string(i);
			m_Asset->Variables.push_back(v);
			m_Dirty = true;
		}

		ImGui::Spacing();
		ImGui::SeparatorText("Events");
		int events = 0;
		for (const auto& n : graph.GetNodes()) {
			if (n.TypeName.rfind("BP.On", 0) != 0) continue;
			auto name = n.Properties.find("Name");
			ImGui::BulletText("%s%s", n.Title.c_str(), name != n.Properties.end() ? (": " + name->second).c_str() : "");
			events++;
		}
		if (!events) ImGui::TextDisabled("Add an event (Events menu)");

		ImGui::EndChild();
		ImGui::PopStyleVar();
	}

} // namespace Lunex
