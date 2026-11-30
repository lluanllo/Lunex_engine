#pragma once

/**
 * @file NodeWidgets.h
 * @brief Node bodies and sidebar pieces shared by the material and blueprint editors
 */

#include "NodeGraphEditor.h"

#include <string>
#include <utility>
#include <vector>

namespace Lunex::UI {

	// Blender curve widget: channel buttons, click to add, drag to move, double-click to delete.
	// The points of channel C are stored in Properties["Curve C"]
	bool CurveWidget(Graph::Node& node, const std::vector<std::string>& channels, float lo, float hi);
	// Color ramp stored in Properties["Stops"]
	bool RampWidget(Graph::Node& node, NodeGraphEditor& editor);
	// Sockets of the group being edited. Returns true when they changed (call SyncInterfaceNodes)
	bool GroupInterface(Graph::NodeGraph& graph, const std::vector<std::pair<const char*, Graph::PinType>>& types);
	// Value of a blueprint variable as text ("1 0 0" for vectors...)
	bool VariableField(const char* id, const std::string& type, std::string& text);

}
