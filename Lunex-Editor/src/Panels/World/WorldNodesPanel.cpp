#include "stpch.h"
#include "WorldNodesPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "Scene/World/World.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"
#include "UI/UICore.h"

#include <imgui.h>

namespace Lunex {

	WorldNodesPanel::WorldNodesPanel() {
		UI::ShadingGraphEditor::Config config;
		config.EditorID = "WorldNodes";
		config.RootName = "World";
		config.OutputType = WorldNodes::Output;
		config.DocumentName = "world";
		config.Tip = "Background into the World Output's Surface. Any texture, color or converter node shapes the sky; "
			"an HDRI straight into the Background keeps its full resolution.";
		config.Root = [] { return World::Get().GetGraph(); };
		config.OnChanged = [] { World::Get().GetGraph()->Touch(); };
		m_Graph = std::make_unique<UI::ShadingGraphEditor>(std::move(config));
	}

	WorldNodesPanel::~WorldNodesPanel() = default;

	void WorldNodesPanel::Open() {
		m_Open = true;
		m_Focus = 3;
		m_Graph->Editor().RequestFrameAll();
	}

	void WorldNodesPanel::OnUpdate() {
		if (m_Open) m_Graph->UpdatePreviews();
	}

	void WorldNodesPanel::OnImGuiRender() {
		if (!m_Open) return;
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.7f, vp->WorkSize.y * 0.6f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.15f, vp->WorkPos.y + vp->WorkSize.y * 0.2f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		EditorLayouts::Place("###WorldNodesPanel");
		const bool visible = ImGui::Begin("World Nodes###WorldNodesPanel", &open,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			DrawToolbar();
			Graph::NodeGraph& graph = *World::Get().GetGraph();
			if (m_Graph->DrawWorkspace(graph, "Shift+A or right-click to add nodes. Background into the World Output's Surface.", m_SidebarRatio))
				graph.Touch();
		}
		ImGui::End();
		if (!open) m_Open = false;
	}

	void WorldNodesPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Frame All")) m_Graph->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Graph->Library().RequestAppend();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bring node groups from a material, another world or a saved .lunodegroup");
		const float right = ImGui::GetWindowContentRegionMax().x;
		ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 20.0f, right - 150.0f));
		m_Graph->DrawPreviewToggle();
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

}
