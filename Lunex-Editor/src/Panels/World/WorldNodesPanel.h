#pragma once

/**
 * @file WorldNodesPanel.h
 * @brief Node editor of the World (Blender's world nodes): World Output, Background,
 * Environment Texture, RGB. Opened from Settings > World. Changes reach the sky through
 * World::ApplyIfChanged (EditorLayer, every frame).
 */

#include "UI/Graph/NodeGraphEditor.h"

#include <memory>

namespace Lunex {

	class WorldNodesPanel {
	public:
		WorldNodesPanel();
		~WorldNodesPanel();

		void Open();
		void OnImGuiRender();

	private:
		bool DrawNodeBody(Graph::Node& node);
		bool DrawEnvironmentBody(Graph::Node& node);

		std::unique_ptr<UI::NodeGraphEditor> m_Editor;
		bool m_Open = false;
		int m_Focus = 0;
	};

}
