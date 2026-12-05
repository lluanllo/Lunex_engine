#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Color nodes: Mix, Invert, Hue / Saturation, curves...

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterColorNodeTypes(NodeTypeRegistrar& reg) {
		auto& mix = reg(MixNode, "Mix", "Color", kColor, 160.0f, [](Node& n) {
			n.Outputs = { Labeled(Out("Result", PinType::Color), "Result"), Labeled(Out("Result Float", PinType::Float), "Result"), Labeled(Out("Result Vector", PinType::Vec3), "Result") };
			n.Inputs = {
				F("Factor", 0.5f, 0.0f, 1.0f),
				Labeled(C("A", glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)), "A"), Labeled(C("B", glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)), "B"),
				Labeled(F("A Float", 0.0f), "A"), Labeled(F("B Float", 0.0f), "B"),
				Labeled(V("A Vector"), "A"), Labeled(V("B Vector"), "B"),
			};
			n.Properties["Data Type"] = "Color";
			n.Properties["Blending"] = "Mix";
			n.Properties["Clamp Result"] = "0";
		});
		mix.Enums = {
			{ "Data Type", { "Color", "Float", "Vector" } },
			{ "Blending", { "Mix", "Darken", "Multiply", "Color Burn", "Lighten", "Screen", "Color Dodge", "Add", "Overlay",
			                "Soft Light", "Linear Light", "Difference", "Exclusion", "Subtract", "Divide", "Hue", "Saturation", "Color", "Value" } },
		};
		mix.Toggles = { "Clamp Result" };
		mix.PinVisible = [](const Node& n, const Pin& p) {
			const std::string t = Prop(n, "Data Type", "Color");
			if (p.Name == "Factor") return true;
			const bool isFloat = p.Name.find("Float") != std::string::npos;
			const bool isVector = p.Name.find("Vector") != std::string::npos;
			if (t == "Float") return isFloat;
			if (t == "Vector") return isVector;
			return !isFloat && !isVector;
		};
		reg(InvertNode, "Invert Color", "Color", kColor, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { F("Fac", 1.0f, 0.0f, 1.0f), C("Color", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)) };
		});
		reg(HueSatValNode, "Hue/Saturation/Value", "Color", kColor, 170.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { F("Hue", 0.5f, 0.0f, 1.0f), F("Saturation", 1.0f, 0.0f, 2.0f), F("Value", 1.0f, 0.0f, 2.0f), F("Fac", 1.0f, 0.0f, 1.0f), C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) };
		});
		reg(BrightContrast, "Brightness/Contrast", "Color", kColor, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), F("Bright", 0.0f), F("Contrast", 0.0f) };
		});
		reg(GammaNode, "Gamma", "Color", kColor, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), F("Gamma", 1.0f, 0.001f, 10.0f) };
		});

		auto& falloff = reg(LightFalloffNode, "Light Falloff", "Color", kColor, 160.0f, [](Node& n) {
			n.Outputs = { Out("Quadratic", PinType::Float), Out("Linear", PinType::Float), Out("Constant", PinType::Float) };
			n.Inputs = { F("Strength", 100.0f), F("Smooth", 0.0f) };
		});
		falloff.Description = "Ray length = distance to the camera in the raster engine";
		reg(RGBCurvesNode, "RGB Curves", "Color", kColor, 240.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { F("Fac", 1.0f, 0.0f, 1.0f), C("Color", glm::vec4(1.0f)) };
			n.Properties["Curve C"] = "0,0;1,1";
			n.Properties["Curve R"] = "0,0;1,1";
			n.Properties["Curve G"] = "0,0;1,1";
			n.Properties["Curve B"] = "0,0;1,1";
			n.Properties["Channel"] = "C";
		});
	}

}
