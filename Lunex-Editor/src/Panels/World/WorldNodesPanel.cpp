#include "stpch.h"
#include "WorldNodesPanel.h"

#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "UI/LunexUI.h"

#include "Scene/World/World.h"
#include "Scene/World/WorldNodes.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <filesystem>

namespace Lunex {

	namespace {
		bool IsHDRI(const std::string& extension) { return extension == ".hdr" || extension == ".exr"; }
	}

	WorldNodesPanel::WorldNodesPanel() {
		m_Editor = std::make_unique<UI::NodeGraphEditor>("WorldNodes");
		m_Editor->Config.RootName = "World";
		m_Editor->Config.DrawNodeBody = [this](Graph::Node& node) { return DrawNodeBody(node); };
		// An HDRI dropped on the canvas: an Environment Texture with it
		m_Editor->Config.OnCanvasDrop = [](Graph::NodeGraph& graph, const ImGuiPayload& payload, const glm::vec2& at) {
			const auto* data = static_cast<const ContentBrowserPayload*>(payload.Data);
			if (data->IsDirectory || !IsHDRI(data->Extension)) return false;
			Graph::Node* node = graph.AddNode(WorldNodes::EnvironmentTexture, at);
			if (node) node->Properties[WorldNodes::ImageProperty] = data->FilePath;
			return node != nullptr;
		};
	}

	WorldNodesPanel::~WorldNodesPanel() = default;

	void WorldNodesPanel::Open() {
		m_Open = true;
		m_Focus = 3;
		m_Editor->RequestFrameAll();
	}

	void WorldNodesPanel::OnImGuiRender() {
		if (!m_Open) return;
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.6f, vp->WorkSize.y * 0.5f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.2f, vp->WorkPos.y + vp->WorkSize.y * 0.25f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		const bool visible = ImGui::Begin("World Nodes###WorldNodesPanel", &open,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			Graph::NodeGraph& graph = *World::Get().GetGraph();
			if (m_Editor->Draw(graph, "Shift+A or right-click to add nodes. Background into the World Output's Surface."))
				graph.Touch();
		}
		ImGui::End();
		if (!open) m_Open = false;
	}

	bool WorldNodesPanel::DrawNodeBody(Graph::Node& node) {
		if (node.TypeName == WorldNodes::RGB)
			return m_Editor->ColorField(node.NodeID, 0, node.Value, ImGui::CalcItemWidth(), 46.0f);
		if (node.TypeName == WorldNodes::EnvironmentTexture) return DrawEnvironmentBody(node);
		return false;
	}

	bool WorldNodesPanel::DrawEnvironmentBody(Graph::Node& node) {
		bool changed = false;
		std::string& image = node.Properties[WorldNodes::ImageProperty];
		const float width = ImGui::CalcItemWidth();
		const std::string name = image.empty() ? std::string("Drop an HDRI") : std::filesystem::path(image).filename().string();

		ImGui::Button(UI::FitText(name, width - 8.0f).c_str(), ImVec2(width, 0.0f));
		if (ImGui::IsItemHovered() && !image.empty()) ImGui::SetTooltip("%s", image.c_str());
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				if (!data->IsDirectory && IsHDRI(data->Extension)) { image = data->FilePath; changed = true; }
			}
			ImGui::EndDragDropTarget();
		}
		if (ImGui::Button("Open...", ImVec2(width, 0.0f))) {
			const std::string file = FileDialogs::OpenFile("HDR images (*.hdr;*.exr)\0*.hdr;*.exr\0");
			if (!file.empty()) { image = file; changed = true; }
		}
		return changed;
	}

}
