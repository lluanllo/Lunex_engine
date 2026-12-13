#pragma once

/**
 * @file LinkDragTool.h
 * @brief Links dragged out of a socket.
 *
 * Dropped on a compatible socket: connected. Released on empty space: the Add menu opens
 * and the new node gets connected. Grabbing a connected input carries its link (Blender):
 * drop it on another input to move it, on empty space to remove it.
 */

#include "UI/Graph/Canvas/CanvasTool.h"

namespace Lunex::UI {

	class AddNodeMenu;

	class LinkDragTool final : public CanvasTool {
	public:
		explicit LinkDragTool(AddNodeMenu& addMenu) : m_AddMenu(addMenu) {}

		void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) override;

	private:
		void DrawCarriedLink(const Graph::NodeGraph& graph, const CanvasState& state) const;

		AddNodeMenu& m_AddMenu;
		Graph::ID m_StartPin = 0;
		Graph::ID m_DetachSource = 0;   // source of the link carried out of an input
	};

}
