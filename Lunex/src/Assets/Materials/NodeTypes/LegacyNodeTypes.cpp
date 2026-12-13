#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Nodes of the first version of the graphs (hidden in the menu, kept to open old materials)

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterLegacyNodeTypes(NodeTypeRegistrar& reg) {
		reg(OutputNode, "Material Output (v1)", "Legacy", kLegacy, 220.0f, [](Node& n) {
			n.Inputs = {
				C("Base Color", glm::vec4(1.0f)), F("Metallic", 0.0f, 0.0f, 1.0f), F("Roughness", 0.5f, 0.0f, 1.0f),
				F("Specular", 0.5f, 0.0f, 1.0f), In("Normal", PinType::Texture), F("Normal Strength", 1.0f),
				F("Ambient Occlusion", 1.0f, 0.0f, 1.0f), C("Emission", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)),
				F("Emission Strength", 0.0f), C("Subsurface Color", glm::vec4(1.0f, 0.35f, 0.25f, 1.0f)), F("Subsurface", 0.0f, 0.0f, 1.0f),
			};
		}).HiddenInMenu = true;
		const_cast<NodeTypeInfo*>(reg.Registry().Get(OutputNode))->Unique = true;
		reg(TextureNode, "Texture Sample (v1)", "Legacy", kLegacy, 220.0f, [](Node& n) {
			n.Outputs = { Out("RGB", PinType::Texture), Out("R", PinType::Float), Out("G", PinType::Float), Out("B", PinType::Float), Out("A", PinType::Float) };
			n.Properties["Path"] = "";
		}).HiddenInMenu = true;
		reg(ColorNode, "Color (v1)", "Legacy", kLegacy, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Value = glm::vec4(1.0f);
		}).HiddenInMenu = true;
		reg(FloatNode, "Value (v1)", "Legacy", kLegacy, 150.0f, [](Node& n) {
			n.Outputs = { Out("Value", PinType::Float) };
			n.Value = glm::vec4(0.5f);
		}).HiddenInMenu = true;
		reg(MultiplyNode, "Multiply (v1)", "Legacy", kLegacy, 150.0f, [](Node& n) {
			n.Inputs = { C("A", glm::vec4(1.0f)), C("B", glm::vec4(1.0f)) };
			n.Outputs = { Out("Result", PinType::Color) };
		}).HiddenInMenu = true;
	}

}
