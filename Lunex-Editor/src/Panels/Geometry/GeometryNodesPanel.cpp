#include "stpch.h"
#include "GeometryNodesPanel.h"

#include "../../Editor/Undo/UndoDocuments.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Log/Log.h"

#include "UI/UICore.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		bool SameFile(const std::filesystem::path& a, const std::filesystem::path& b) {
			std::error_code ec;
			return std::filesystem::equivalent(a, b, ec);
		}
	}

	GeometryNodesPanel::GeometryNodesPanel() {
		UI::GeometryGraphEditor::Config config;
		config.Root = [this] { return m_Asset ? m_Asset->Graph : nullptr; };
		config.OnChanged = [this] { if (m_Asset && m_Asset->Graph) m_Asset->Graph->Touch(); };
		config.EntityNames = [this] {
			std::vector<std::string> names;
			if (m_Scene)
				for (auto e : m_Scene->GetAllEntitiesWith<TagComponent, MeshComponent>()) names.push_back(Entity{ e, m_Scene.get() }.GetName());
			return names;
		};
		config.NodeMessage = [this](const Graph::Node& node, std::string& text) {
			auto it = m_Errors.find(node.NodeID);
			if (it == m_Errors.end()) return false;
			text = it->second;
			return true;
		};
		m_Graph = std::make_unique<UI::GeometryGraphEditor>(std::move(config));
		s_Instance = this;
	}

	GeometryNodesPanel::~GeometryNodesPanel() {
		if (s_Instance == this) s_Instance = nullptr;
	}

	std::filesystem::path GeometryNodesPanel::CreateForEntity(const std::string& entityName) {
		const std::filesystem::path dir = Project::GetActive() ? Project::GetActiveAssetDirectory() / "GeometryNodes" : std::filesystem::path("GeometryNodes");
		std::string base = entityName.empty() ? "GeometryNodes" : entityName;
		for (char& c : base) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
		const std::string extension = GeometryNodes::kAssetExtension;
		std::filesystem::path path = dir / (base + extension);
		for (int i = 1; std::filesystem::exists(path); i++) path = dir / (base + "_" + std::to_string(i) + extension);
		GeometryNodes::GeometryNodesAsset::CreateNew(path);
		LNX_LOG_INFO("Geometry nodes created: {0}", path.string());
		return path;
	}

	void GeometryNodesPanel::Open(const std::filesystem::path& path) {
		if (m_Asset && m_Dirty) Save();
		// The shared graph: the entities using it follow the edits
		m_Asset = GeometryNodes::GeometryNodesAsset::GetOrLoad(path);
		if (!m_Asset || !m_Asset->Graph) { LNX_LOG_ERROR("Cannot open geometry nodes {0}", path.string()); m_Asset = nullptr; return; }
		if (Project::GetActive()) m_Graph->SetProjectAssets(Project::GetActiveAssetDirectory());
		m_Graph->Editor().ExitAllGroups();
		m_Graph->Editor().RequestFrameAll();
		m_Open = true;
		m_Dirty = false;
		m_SeenVersion = m_Asset->Graph->GetVersion();
		m_Focus = 3;
	}

	void GeometryNodesPanel::Save() {
		if (!m_Asset) return;
		if (m_Asset->Save()) { m_Dirty = false; m_SeenVersion = m_Asset->Graph->GetVersion(); }
		else LNX_LOG_ERROR("Failed to save geometry nodes {0}", m_Asset->Path.string());
	}

	Entity GeometryNodesPanel::FindViewed() {
		if (!m_Scene || !m_Asset) return {};
		auto view = m_Scene->GetAllEntitiesWith<GeometryNodesComponent>();
		for (auto e : view) {
			const auto& component = view.get<GeometryNodesComponent>(e);
			if (!component.GraphPath.empty() && SameFile(Project::ResolveAssetPath(component.GraphPath), m_Asset->Path)) return Entity{ e, m_Scene.get() };
		}
		return {};
	}

	void GeometryNodesPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset || !m_Asset->Graph) return;
		UndoDocuments::TrackGraph(m_Asset->Name, m_Asset->Graph, [this] { m_Dirty = true; });
		if (m_Asset->Graph->GetVersion() != m_SeenVersion) { m_Dirty = true; m_SeenVersion = m_Asset->Graph->GetVersion(); }

		m_Viewed = FindViewed();
		m_Errors.clear();
		if (m_Viewed)
			for (const auto& message : m_Viewed.GetComponent<GeometryNodesComponent>().State.Errors)
				if (message.Node) m_Errors[message.Node] += (m_Errors.count(message.Node) ? "\n" : "") + message.Text;

		const std::string title = "Geometry Nodes - " + m_Asset->Name + (m_Dirty ? " *" : "") + "###GeometryNodesPanel";
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.8f, vp->WorkSize.y * 0.75f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.1f, vp->WorkPos.y + vp->WorkSize.y * 0.12f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::GeometryNodesEditor);
			if (Shortcuts::Pressed("GeometryNodes.Save")) Save();
			DrawToolbar();
			if (m_Graph->DrawWorkspace(*m_Asset->Graph, "Shift+A or right-click to add nodes. The Group Output's Geometry is what the entity shows.",
				m_SidebarRatio, [this] { DrawStatus(); }))
				m_Asset->Graph->Touch();
		}
		ImGui::End();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void GeometryNodesPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Graph->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Graph->Library().RequestAppend();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bring node groups from other geometry nodes or a saved .lunodegroup");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		if (Entity viewed = m_Viewed) {
			const auto& state = viewed.GetComponent<GeometryNodesComponent>().State;
			if (!state.Errors.empty()) ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.25f, 1.0f), "%s: %d errors", viewed.GetName().c_str(), static_cast<int>(state.Errors.size()));
			else ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "%s: %d triangles", viewed.GetName().c_str(), static_cast<int>(state.Triangles));
		}
		else ImGui::TextDisabled("No entity of the scene uses this graph");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void GeometryNodesPanel::DrawStatus() {
		if (!m_Viewed) return;
		const auto& errors = m_Viewed.GetComponent<GeometryNodesComponent>().State.Errors;
		if (errors.empty()) return;
		ImGui::Spacing();
		ImGui::SeparatorText("Messages");
		for (const auto& m : errors) ImGui::TextWrapped("! %s", m.Text.c_str());
	}

}
