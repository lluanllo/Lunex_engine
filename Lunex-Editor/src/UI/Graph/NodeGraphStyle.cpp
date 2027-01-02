#include "stpch.h"
#include "NodeGraphStyle.h"

#include <imgui_node_editor.h>

#include <map>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	ImVec4 PinTypeColor(PinType type) {
		switch (type) {
			case PinType::Float:   return ImVec4(0.63f, 0.63f, 0.63f, 1.0f);
			case PinType::Vec2:
			case PinType::Vec3:    return ImVec4(0.39f, 0.39f, 0.78f, 1.0f);
			case PinType::Color:
			case PinType::Texture: return ImVec4(0.78f, 0.78f, 0.16f, 1.0f);
			case PinType::Shader:  return ImVec4(0.39f, 0.78f, 0.39f, 1.0f);
			case PinType::Flow:    return ImVec4(0.95f, 0.95f, 0.95f, 1.0f);
			case PinType::Bool:    return ImVec4(0.80f, 0.65f, 0.84f, 1.0f);
			case PinType::Int:     return ImVec4(0.35f, 0.55f, 0.36f, 1.0f);
			case PinType::String:  return ImVec4(0.44f, 0.70f, 1.00f, 1.0f);
			case PinType::Entity:  return ImVec4(0.00f, 0.84f, 0.64f, 1.0f);
			case PinType::Geometry: return ImVec4(0.00f, 0.84f, 0.64f, 1.0f);
			case PinType::Material: return ImVec4(0.92f, 0.46f, 0.51f, 1.0f);
			case PinType::Pose:    return ImVec4(0.30f, 0.78f, 0.95f, 1.0f);
			case PinType::Transition: return ImVec4(0.98f, 0.72f, 0.28f, 1.0f);
			case PinType::Behavior: return ImVec4(0.72f, 0.76f, 0.82f, 1.0f);
			case PinType::Sound: return ImVec4(0.96f, 0.50f, 0.66f, 1.0f);
			case PinType::Form:    return ImVec4(0.00f, 0.84f, 0.64f, 1.0f);
			case PinType::Feed:    return ImVec4(1.00f, 0.55f, 0.18f, 1.0f);
			case PinType::Pull:    return ImVec4(0.45f, 0.66f, 1.00f, 1.0f);
			case PinType::Matter:  return ImVec4(0.90f, 0.90f, 0.92f, 1.0f);
			default:               return ImVec4(0.55f, 0.55f, 0.55f, 1.0f);
		}
	}

	ImVec4 CategoryColor(const std::string& category) {
		static const std::map<std::string, ImVec4> colors = {
			{ "Input",     ImVec4(0.514f, 0.192f, 0.290f, 1.0f) },
			{ "Output",    ImVec4(0.388f, 0.075f, 0.153f, 1.0f) },
			{ "Shader",    ImVec4(0.169f, 0.396f, 0.169f, 1.0f) },
			{ "Texture",   ImVec4(0.475f, 0.275f, 0.114f, 1.0f) },
			{ "Color",     ImVec4(0.427f, 0.412f, 0.153f, 1.0f) },
			{ "Vector",    ImVec4(0.235f, 0.235f, 0.514f, 1.0f) },
			{ "Converter", ImVec4(0.141f, 0.384f, 0.514f, 1.0f) },
			{ "Nature",    ImVec4(0.16f, 0.36f, 0.22f, 1.0f) },
			{ "Utilities", ImVec4(0.141f, 0.384f, 0.514f, 1.0f) },
			{ "Displacement", ImVec4(0.235f, 0.235f, 0.514f, 1.0f) },
			{ "Group",     ImVec4(0.161f, 0.380f, 0.322f, 1.0f) },
			{ "Layout",    ImVec4(0.30f, 0.30f, 0.32f, 1.0f) },
			// Blueprints
			{ "Events",    ImVec4(0.55f, 0.12f, 0.12f, 1.0f) },
			{ "Flow",      ImVec4(0.30f, 0.30f, 0.32f, 1.0f) },
			{ "Transform", ImVec4(0.16f, 0.36f, 0.55f, 1.0f) },
			{ "Physics",   ImVec4(0.46f, 0.30f, 0.12f, 1.0f) },
			{ "Material",  ImVec4(0.18f, 0.42f, 0.24f, 1.0f) },
			{ "Particles", ImVec4(0.52f, 0.22f, 0.50f, 1.0f) },
			{ "Input Devices", ImVec4(0.514f, 0.192f, 0.290f, 1.0f) },
			{ "Math",      ImVec4(0.141f, 0.384f, 0.514f, 1.0f) },
			// Simulations
			{ "Shapes",    ImVec4(0.05f, 0.42f, 0.34f, 1.0f) },
			{ "Emitters",  ImVec4(0.60f, 0.27f, 0.07f, 1.0f) },
			{ "Forces",    ImVec4(0.16f, 0.32f, 0.60f, 1.0f) },
			{ "Simulation", ImVec4(0.36f, 0.24f, 0.52f, 1.0f) },
			{ "Modulators", ImVec4(0.45f, 0.38f, 0.10f, 1.0f) },
			{ "Debug",     ImVec4(0.35f, 0.35f, 0.38f, 1.0f) },
			{ "Entity",    ImVec4(0.05f, 0.42f, 0.36f, 1.0f) },
			{ "Audio",     ImVec4(0.52f, 0.20f, 0.30f, 1.0f) },
			{ "Interface", ImVec4(0.10f, 0.40f, 0.45f, 1.0f) },
			{ "Game",      ImVec4(0.36f, 0.24f, 0.52f, 1.0f) },
			{ "Rendering", ImVec4(0.18f, 0.42f, 0.24f, 1.0f) },
			{ "World",     ImVec4(0.20f, 0.36f, 0.50f, 1.0f) },
			{ "Settings",  ImVec4(0.34f, 0.34f, 0.40f, 1.0f) },
			{ "Animation", ImVec4(0.45f, 0.22f, 0.52f, 1.0f) },
			// Animation graphs
			{ "Pose",      ImVec4(0.12f, 0.40f, 0.52f, 1.0f) },
			{ "Blends",    ImVec4(0.16f, 0.34f, 0.58f, 1.0f) },
			{ "Bones",     ImVec4(0.42f, 0.30f, 0.14f, 1.0f) },
			{ "Procedural", ImVec4(0.16f, 0.40f, 0.30f, 1.0f) },
			{ "State Machine", ImVec4(0.52f, 0.34f, 0.10f, 1.0f) },
			{ "Values",    ImVec4(0.141f, 0.384f, 0.514f, 1.0f) },
			{ "Text",      ImVec4(0.18f, 0.34f, 0.56f, 1.0f) },
			{ "Variables", ImVec4(0.20f, 0.44f, 0.18f, 1.0f) },
			{ "Lists",     ImVec4(0.26f, 0.42f, 0.14f, 1.0f) },
		};
		auto it = colors.find(category);
		return it != colors.end() ? it->second : ImVec4(0.32f, 0.32f, 0.34f, 1.0f);
	}

	void ApplyNodeEditorStyle() {
		auto& style = ed::GetStyle();
		style.NodePadding = ImVec4(0, 0, 0, 0);
		style.NodeRounding = 5.0f;
		style.NodeBorderWidth = 1.0f;
		style.HoveredNodeBorderWidth = 1.5f;
		style.SelectedNodeBorderWidth = 2.0f;
		style.PinRounding = 0.0f;
		style.PinBorderWidth = 0.0f;
		style.LinkStrength = 80.0f;
		style.Colors[ed::StyleColor_Bg] = ImVec4(0.114f, 0.114f, 0.114f, 1.0f);
		style.Colors[ed::StyleColor_Grid] = ImVec4(1.0f, 1.0f, 1.0f, 0.045f);
		style.Colors[ed::StyleColor_NodeBg] = ImVec4(0.188f, 0.188f, 0.188f, 0.97f);
		style.Colors[ed::StyleColor_NodeBorder] = ImVec4(0.06f, 0.06f, 0.06f, 1.0f);
		style.Colors[ed::StyleColor_HovNodeBorder] = ImVec4(0.85f, 0.85f, 0.85f, 0.6f);
		style.Colors[ed::StyleColor_SelNodeBorder] = ImVec4(1.0f, 0.63f, 0.20f, 1.0f);
		style.Colors[ed::StyleColor_SelLinkBorder] = ImVec4(1.0f, 0.63f, 0.20f, 1.0f);
		style.Colors[ed::StyleColor_PinRect] = ImVec4(1.0f, 1.0f, 1.0f, 0.15f);
		style.Colors[ed::StyleColor_PinRectBorder] = ImVec4(0, 0, 0, 0);
		// The selection rectangle is drawn by the box select tool above the nodes (the built-in one sits under them)
		style.Colors[ed::StyleColor_NodeSelRect] = ImVec4(0, 0, 0, 0);
		style.Colors[ed::StyleColor_NodeSelRectBorder] = ImVec4(0, 0, 0, 0);
		style.Colors[ed::StyleColor_LinkSelRect] = ImVec4(0, 0, 0, 0);
		style.Colors[ed::StyleColor_LinkSelRectBorder] = ImVec4(0, 0, 0, 0);
	}

}
