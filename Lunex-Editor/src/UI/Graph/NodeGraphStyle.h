#pragma once

/**
 * @file NodeGraphStyle.h
 * @brief Look of the node canvases: socket colours by type, header colours by category
 * (Blender palette) and the imgui-node-editor style.
 */

#include "Graph/NodeGraph.h"

#include <imgui.h>

#include <string>

namespace Lunex::UI {

	// Socket and link colour of a pin type
	ImVec4 PinTypeColor(Graph::PinType type);
	// Header colour of a node category (material and blueprint categories)
	ImVec4 CategoryColor(const std::string& category);
	// Style of the current imgui-node-editor context (call between SetCurrentEditor calls)
	void ApplyNodeEditorStyle();

	inline ImU32 ToU32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

}
