#pragma once

/**
 * @file LinkStrokeTool.h
 * @brief Right-button strokes over the links: Ctrl cuts them (knife), Shift adds reroutes.
 * Links leaving the same output share one reroute and fork from it (Blender).
 */

#include "UI/Graph/Canvas/CanvasTool.h"

#include <vector>

namespace Lunex::UI {

	class LinkStrokeTool final : public CanvasTool {
	public:
		void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) override;
		void DrawOverlay(ImDrawList& drawList) const override;

	private:
		enum class Mode { None, Knife, Reroute };
		struct Hit { Graph::ID LinkID, From, To; ImVec2 At; };

		std::vector<Hit> FindCrossedLinks(const Graph::NodeGraph& graph, const CanvasState& state) const;
		bool Cut(Graph::NodeGraph& graph, const std::vector<Hit>& hits);
		bool AddReroutes(Graph::NodeGraph& graph, const std::vector<Hit>& hits);

		Mode m_Mode = Mode::None;
		std::vector<ImVec2> m_Points;        // canvas space
		std::vector<ImVec2> m_Screen;        // this frame, for the overlay
		Mode m_ScreenMode = Mode::None;
	};

}
