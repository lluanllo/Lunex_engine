#pragma once

/**
 * @file WorldNodesPanel.h
 * @brief Node editor of the World (Blender's world nodes), opened from Settings > World. The same
 * editor as the materials (ShadingGraphEditor): every shading node, node bodies, previews, the
 * Viewer, groups, details. Changes reach the sky through World::ApplyIfChanged (EditorLayer, every frame).
 */

#include "UI/Graph/ShadingGraphEditor.h"

#include <filesystem>
#include <memory>

namespace Lunex {

	class WorldNodesPanel {
	public:
		WorldNodesPanel();
		~WorldNodesPanel();

		void Open();
		// Node previews (outside ImGui)
		void OnUpdate();
		void OnImGuiRender();
		void SetProjectAssets(const std::filesystem::path& assets) { m_Graph->SetProjectAssets(assets); }

	private:
		void DrawToolbar();

		std::unique_ptr<UI::ShadingGraphEditor> m_Graph;
		bool m_Open = false;
		int m_Focus = 0;
		float m_SidebarRatio = 0.22f;
	};

}
