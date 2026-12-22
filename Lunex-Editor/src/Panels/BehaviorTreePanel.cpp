#include "stpch.h"
#include "BehaviorTreePanel.h"

#include "../Editor/Undo/UndoDocuments.h"
#include "AI/BehaviorRun.h"
#include "Log/Log.h"
#include "Panels/BehaviorParamFields.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"

#include "UI/UICore.h"
#include "UI/Controls/UIText.h"
#include "UI/Graph/NodeWidgets.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	using namespace Graph;
	using AI::Status;

	namespace {
		const ImVec4 kGood(0.45f, 0.85f, 0.45f, 1.0f), kBad(0.95f, 0.55f, 0.25f, 1.0f);

		std::string Seconds(float s) { char b[32]; snprintf(b, sizeof(b), "%.1f s", s); return b; }
	}

	// ------------------------------------------------------------------ setup

	BehaviorTreePanel::BehaviorTreePanel() {
		UI::GraphWorkspace::Config c;
		c.EditorID = "BehaviorTree";
		c.RootName = "Behavior Tree";
		c.DocumentName = "behavior tree";
		c.OutputType = AI::RootType;
		c.LibraryFilter = "Behavior trees (*.lubehavior)\0*.lubehavior\0";
		c.Tip = "The children of a node run from top to bottom. Selector: the first that succeeds. Sequence: all of them while they succeed. "
			"Put conditions, decorators and services between a node and its branch. "
			"The blackboard is what the AI knows: scripts (behavior.SetEntity...) and blueprints read and write it as well.";
		c.Hints = "Shift+A Add | Drag a link to empty space: add a child | G Move | Ctrl+RMB drag Cut links | X Delete | Drop a .lubehavior: Run Tree | Ctrl+S Save";
		c.Root = [this]() -> std::shared_ptr<NodeGraph> { return m_Tree ? m_Tree->Graph : nullptr; };
		c.OnChanged = [this] { m_Dirty = true; };
		c.DrawNodeDetails = [this](Node& node, float width) { return BehaviorFields::DrawParams(*m_Tree, node, m_Scene.get(), width); };
		m_Workspace = std::make_unique<UI::GraphWorkspace>(std::move(c));

		UI::NodeGraphConfig& canvas = m_Workspace->Editor().Config;
		canvas.EnableGroups = false;   // (a part that repeats is another tree: Run Tree)
		canvas.DrawNodeBody = [this](Node& node) { return DrawBody(node); };
		canvas.GetNodeActivity = [this](const Node& node) { return Glow(node); };
		canvas.GetNodeBadge = [this](const Node& node, std::string& text) { return Badge(node, text); };
		canvas.GetLinkActivity = [this](const Link& link) {
			const Node* to = m_Run ? m_Tree->Graph->FindPinOwner(link.ToPin) : nullptr;
			const AI::Memory* m = to ? Live(*to) : nullptr;
			return m && m->Now == Status::Running ? 1.0f : 0.0f;
		};
		canvas.OnCanvasDrop = [](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
			const std::filesystem::path file = static_cast<const ContentBrowserPayload*>(payload.Data)->FilePath;
			if (AssetFileTypes::Extension(file) != AI::BehaviorExtension) return false;
			Node* node = g.AddNode("BT.Subtree", at);
			if (node) node->Properties["Tree"] = Stored(file);
			return node != nullptr;
		};
		s_Instance = this;
	}

	BehaviorTreePanel::~BehaviorTreePanel() { if (s_Instance == this) s_Instance = nullptr; }

	void BehaviorTreePanel::Open(const std::filesystem::path& path, Entity watched) { if (s_Instance) s_Instance->OpenFile(path, watched); }

	std::filesystem::path BehaviorTreePanel::CreateIn(const std::filesystem::path& folder, const std::string& name) {
		std::filesystem::path path = folder / (name + AI::BehaviorExtension);
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / (name + "_" + std::to_string(i) + AI::BehaviorExtension);
		if (!AI::BehaviorTree::CreateNew(path)) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Behavior tree created: {0}", path.string());
		return path;
	}

	std::string BehaviorTreePanel::Stored(const std::filesystem::path& path) {
		if (!Project::GetActive()) return path.generic_string();
		std::error_code ec;
		const auto relative = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
		return !ec && !relative.empty() && *relative.begin() != ".." ? relative.generic_string() : path.generic_string();
	}

	void BehaviorTreePanel::OpenFile(const std::filesystem::path& path, Entity watched) {
		const auto tree = AI::BehaviorTree::GetOrLoad(path);
		if (!tree) { LNX_LOG_ERROR("Cannot open behavior tree {0}", path.string()); return; }
		if (tree != m_Tree) {
			if (m_Tree && m_Dirty) Save();
			m_Tree = tree;
			m_Dirty = false;
			m_Workspace->Editor().RequestFrameAll();
		}
		m_Watched = watched ? static_cast<uint64_t>(watched.GetUUID()) : 0;
		m_Open = true;
		m_Focus = 3;
	}

	void BehaviorTreePanel::Save() {
		if (!m_Tree) return;
		if (m_Tree->Save()) m_Dirty = false;
		else LNX_LOG_ERROR("Failed to save behavior tree {0}", m_Tree->Path.string());
	}

	// ------------------------------------------------------------------ frame

	void BehaviorTreePanel::Number(const Node& node) {
		if (!m_Order.emplace(node.NodeID, static_cast<int>(m_Order.size())).second) return;
		const AI::NodeDef* def = AI::FindBehavior(node.TypeName);
		for (const Node* child : AI::ChildrenOf(*m_Tree->Graph, node)) {
			Number(*child);
			if (!def || def->Kind != AI::NodeKind::Composite) break;   // (only its first one runs)
		}
	}

	void BehaviorTreePanel::OnImGuiRender() {
		if (!m_Open || !m_Tree || !m_Tree->Graph) return;
		UndoDocuments::TrackBehavior(m_Tree, [this] { m_Dirty = true; });

		// What runs it
		const auto running = AI::BehaviorRun::FindRunning(*m_Tree);
		const auto it = std::find_if(running.begin(), running.end(), [this](AI::BehaviorRun* r) { return r->Owner() == m_Watched; });
		m_Run = it != running.end() ? *it : running.empty() ? nullptr : running.front();
		m_Order.clear();
		if (const Node* root = m_Tree->Graph->FindNodeByType(AI::RootType)) Number(*root);

		const std::string title = "Behavior Tree - " + m_Tree->Path.stem().string() + (m_Dirty ? " *" : "") + "###BehaviorTreePanel";
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.8f, vp->WorkSize.y * 0.75f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.1f, vp->WorkPos.y + vp->WorkSize.y * 0.12f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::BehaviorEditor);
			if (Shortcuts::Pressed("BehaviorTree.Save")) Save();
			DrawToolbar();
			if (m_Workspace->Draw(*m_Tree->Graph, "Shift+A or right-click to add nodes. Link them to the Root.", m_SidebarRatio, [this] { DrawBlackboard(); })) {
				m_Tree->Graph->Touch();
				m_Dirty = true;
			}
		}
		ImGui::End();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void BehaviorTreePanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Workspace->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Arrange")) { AI::Arrange(*m_Tree->Graph); m_Dirty = true; m_Workspace->Editor().RequestFrameAll(); }
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Puts every node in its place, in the order they run");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		const auto name = [this](const AI::BehaviorRun& run) {
			Entity e = m_Scene ? m_Scene->GetEntityByUUID(UUID(run.Owner())) : Entity{};
			return e ? e.GetName() : std::string("(destroyed)");
		};
		if (m_Run) {
			ImGui::SetNextItemWidth(170.0f);
			if (ImGui::BeginCombo("##watched", name(*m_Run).c_str())) {
				for (AI::BehaviorRun* run : AI::BehaviorRun::FindRunning(*m_Tree)) {
					ImGui::PushID(run);
					if (ImGui::Selectable(name(*run).c_str(), run == m_Run)) m_Watched = run->Owner();
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("The entity that is shown");
			ImGui::SameLine();
			const std::string doing = m_Run->Current();
			ImGui::TextColored(kGood, "%s", doing.empty() ? "Nothing to do" : doing.c_str());
			ImGui::SameLine();
			if (ImGui::SmallButton("Restart")) m_Run->Restart();
		}
		else ImGui::TextDisabled("Nothing runs it now. Add it to an entity (Behavior Tree) and press Play");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// ------------------------------------------------------------------ blackboard

	void BehaviorTreePanel::DrawBlackboard() {
		auto& keys = m_Tree->Keys;
		bool changed = false;
		int remove = -1;
		std::string from, to;
		ImGui::Spacing();
		ImGui::SeparatorText("Blackboard");
		const float width = ImGui::GetContentRegionAvail().x;
		for (size_t i = 0; i < keys.size(); i++) {
			AI::BlackboardKey& key = keys[i];
			ImGui::PushID(static_cast<int>(i));
			char name[64];
			strncpy_s(name, key.Name.c_str(), sizeof(name) - 1);
			ImGui::SetNextItemWidth(width * 0.5f);
			ImGui::InputText("##name", name, sizeof(name));
			if (ImGui::IsItemDeactivatedAfterEdit() && name[0] && !m_Tree->FindKey(name)) { from = key.Name; to = name; }
			ImGui::SameLine();
			ImGui::SetNextItemWidth(width * 0.5f - ImGui::GetFrameHeight() - 16.0f);
			if (ImGui::BeginCombo("##type", key.Type.c_str())) {
				for (const std::string& type : AI::BlackboardTypes())
					if (ImGui::Selectable(type.c_str(), type == key.Type) && type != key.Type) { key.Type = type; key.Default.clear(); changed = true; }
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove the key");

			changed |= ImGui::Checkbox("##exposed", &key.Exposed);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Exposed: every entity can have its own value (Behavior Tree, in the inspector)");
			ImGui::SameLine();
			if (key.Type == "Entity") ImGui::TextDisabled(key.Exposed ? "Picked on each entity" : "Empty at the start");
			else if (key.Type == "Vector" && key.Default.empty()) {
				if (ImGui::Button("Empty at the start", ImVec2(-FLT_MIN, 0.0f))) { key.Default = "0 0 0"; changed = true; }
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to give it a value");
			}
			else {
				ImGui::SetNextItemWidth(-FLT_MIN);
				changed |= UI::VariableField("##default", key.Type, key.Default);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Value at the start");
			}
			if (m_Run && m_Scene) ImGui::TextColored(m_Run->Board().IsSet(*m_Scene, key.Name) ? kGood : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "Now: %s", m_Run->Board().Text(*m_Scene, key.Name).c_str());
			ImGui::PopID();
			ImGui::Spacing();
		}
		if (!from.empty()) { m_Tree->RenameKey(from, to); changed = true; }
		if (remove >= 0) { keys.erase(keys.begin() + remove); changed = true; }

		if (ImGui::Button("+ Key", ImVec2(width, 0))) ImGui::OpenPopup("##addkey");
		if (ImGui::BeginPopup("##addkey")) {
			for (const std::string& type : AI::BlackboardTypes())
				if (ImGui::MenuItem(type.c_str())) { keys.push_back({ BehaviorFields::FreeKeyName(*m_Tree, BehaviorFields::NameFor(type)), type, "", false }); changed = true; }
			ImGui::EndPopup();
		}

		// What scripts put there without it being declared
		if (m_Run && m_Scene)
			for (const auto& [key, entry] : m_Run->Board().All())
				if (!m_Tree->FindKey(key)) ImGui::TextDisabled("%s: %s  (not declared here)", key.c_str(), m_Run->Board().Text(*m_Scene, key).c_str());
		if (changed) { m_Tree->Graph->Touch(); m_Dirty = true; }
	}

	// ------------------------------------------------------------------ canvas

	const AI::Memory* BehaviorTreePanel::Live(const Node& node) const { return m_Run ? m_Run->Find(node.NodeID) : nullptr; }

	float BehaviorTreePanel::Glow(const Node& node) const {
		const AI::Memory* m = Live(node);
		if (!m) return 0.0f;
		return m->Now == Status::Running ? 1.0f : 0.5f * std::clamp(1.0f - (m_Run->Now() - m->Ended) * 2.0f, 0.0f, 1.0f);
	}

	bool BehaviorTreePanel::Badge(const Node& node, std::string& text) const {
		const AI::Memory* m = Live(node);
		const AI::NodeDef* def = AI::FindBehavior(node.TypeName);
		if (!m || !def) return false;
		if (node.TypeName == "BT.Cooldown" && m->Until > m_Run->Now()) text = "ready in " + Seconds(m->Until - m_Run->Now());
		else if (m->Now == Status::Running) { if (def->Kind == AI::NodeKind::Task) text = Seconds(m->Time); }
		else if (m_Run->Now() - m->Ended < 1.0f && m->Now != Status::Idle)
			text = m->Now == Status::Success ? "succeeded" : m->Now == Status::Failure ? (def->Test ? "no" : "failed") : "stopped";
		return !text.empty();
	}

	// Its place in the order and what it is set to
	bool BehaviorTreePanel::DrawBody(const Node& node) const {
		const AI::NodeDef* def = AI::FindBehavior(node.TypeName);
		if (!def || def->Kind == AI::NodeKind::Root) return false;
		const auto place = m_Order.find(node.NodeID);
		if (place == m_Order.end()) { ImGui::TextColored(kBad, "Not used"); return false; }
		const std::string number = std::to_string(place->second);
		ImGui::TextDisabled("%s", number.c_str());
		if (!def->Summary) return false;
		ImGui::SameLine(0.0f, 6.0f);
		const NodeTypeInfo* info = AI::BehaviorRegistry().Get(node.TypeName);
		const float wrap = (info ? info->Width : 160.0f) - 30.0f - ImGui::CalcTextSize(number.c_str()).x;
		ImGui::TextColored(ImVec4(0.78f, 0.81f, 0.85f, 1.0f), "%s", UI::FitText(def->Summary(node), wrap).c_str());
		return false;
	}

}
