#include "stpch.h"
#include "MaterialGraphPanel.h"
#include "UI/Controls/ValueSlider.h"

#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "../Editor/Undo/UndoDocuments.h"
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
		UI::ShadingGraphEditor::Config config;
		config.EditorID = "MaterialNodeEditor";
		config.RootName = "Material";
		config.OutputType = MaterialGraph::MaterialOutput;
		config.DocumentName = "material";
		config.Tip = "Name a Value or RGB node to change it per entity from scripts (Material.SetParameter).";
		config.Root = [this] { return m_Material ? m_Material->GetNodeGraph() : nullptr; };
		config.OnChanged = [this] { OnGraphChanged(); };
		m_Graph = std::make_unique<UI::ShadingGraphEditor>(std::move(config));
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
		m_Graph->Editor().RequestFrameAll();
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
		m_Graph->UpdatePreviews();
	}

	// ============================================================================
	// WINDOW
	// ============================================================================

	void MaterialGraphPanel::OnImGuiRender() {
		if (!IsOpen()) return;
		UndoDocuments::TrackGraph(m_Material->GetName(), m_Material->GetNodeGraph(), [this, weak = std::weak_ptr<MaterialAsset>(m_Material)] {
			Ref<MaterialAsset> material = weak.lock();
			if (!material) return;
			const auto messages = material->RebuildGraph();
			material->MarkDirty();
			if (material == m_Material) { m_Messages = messages; m_Dirty = true; m_Graph->InvalidatePreviews(); }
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

			if (auto graph = m_Material->GetNodeGraph())
				if (m_Graph->DrawWorkspace(*graph, "Shift+A or right-click to add nodes", m_SidebarRatio, [this] { DrawMessages(); })) OnGraphChanged();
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
		if (ImGui::Button("Frame All")) m_Graph->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Graph->Library().RequestAppend();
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
		m_Graph->DrawPreviewToggle();

		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// ============================================================================
	// SIDEBAR
	// ============================================================================

	void MaterialGraphPanel::DrawMessages() {
		if (m_Messages.empty()) return;
		ImGui::Spacing();
		ImGui::SeparatorText("Messages");
		for (const auto& m : m_Messages) ImGui::TextWrapped("! %s", m.c_str());
	}

} // namespace Lunex
