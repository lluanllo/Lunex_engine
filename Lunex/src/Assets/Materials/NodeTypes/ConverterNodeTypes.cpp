#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Converter nodes: Math, Map Range, Clamp, Color Ramp, separate / combine, Shader to RGB...

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterConverterNodeTypes(NodeTypeRegistrar& reg) {
		auto& math = reg(MathNode, "Math", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Value", PinType::Float) };
			n.Inputs = { Labeled(F("A", 0.5f), "Value"), Labeled(F("B", 0.5f), "Value"), Labeled(F("C", 0.5f), "Value") };
			n.Properties["Operation"] = "Add";
			n.Properties["Clamp"] = "0";
		});
		math.Enums = { { "Operation", { "Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Power", "Logarithm",
			"Square Root", "Inverse Square Root", "Absolute", "Exponent", "Minimum", "Maximum", "Less Than", "Greater Than",
			"Sign", "Compare", "Smooth Minimum", "Smooth Maximum", "Round", "Floor", "Ceil", "Truncate", "Fraction",
			"Truncated Modulo", "Floored Modulo", "Wrap", "Snap", "Ping-Pong", "Sine", "Cosine", "Tangent", "Arcsine",
			"Arccosine", "Arctangent", "Arctan2", "Hyperbolic Sine", "Hyperbolic Cosine", "Hyperbolic Tangent",
			"To Radians", "To Degrees" } } };
		math.Toggles = { "Clamp" };
		math.PinVisible = [](const Node& n, const Pin& p) {
			const std::string op = Prop(n, "Operation", "Add");
			if (p.Name == "B") return !IsUnaryMath(op);
			if (p.Name == "C") return MathUsesC(op);
			return true;
		};
		auto& mapRange = reg(MapRangeNode, "Map Range", "Converter", kConverter, 160.0f, [](Node& n) {
			n.Outputs = { Out("Result", PinType::Float) };
			n.Inputs = { F("Value", 1.0f), F("From Min", 0.0f), F("From Max", 1.0f), F("To Min", 0.0f), F("To Max", 1.0f), F("Steps", 4.0f) };
			n.Properties["Interpolation"] = "Linear";
			n.Properties["Clamp"] = "1";
		});
		mapRange.Enums = { { "Interpolation", { "Linear", "Stepped Linear", "Smooth Step", "Smoother Step" } } };
		mapRange.Toggles = { "Clamp" };
		mapRange.PinVisible = [](const Node& n, const Pin& p) {
			return p.Name != "Steps" || Prop(n, "Interpolation", "Linear") == "Stepped Linear";
		};
		auto& clamp = reg(ClampNode, "Clamp", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Labeled(Out("Result", PinType::Float), "Result") };
			n.Inputs = { F("Value", 1.0f), F("Min", 0.0f), F("Max", 1.0f) };
			n.Properties["Clamp Type"] = "Min Max";
		});
		clamp.Enums = { { "Clamp Type", { "Min Max", "Range" } } };
		auto& ramp = reg(ColorRampNode, "Color Ramp", "Converter", kConverter, 240.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Alpha", PinType::Float) };
			n.Inputs = { F("Fac", 0.5f, 0.0f, 1.0f) };
			n.Properties["Stops"] = "0:0,0,0,1;1:1,1,1,1";
			n.Properties["Interpolation"] = "Linear";
		});
		ramp.Enums = { { "Interpolation", { "Linear", "Ease", "Constant" } } };
		auto& sep = reg(SeparateColor, "Separate Color", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Red", PinType::Float), Out("Green", PinType::Float), Out("Blue", PinType::Float), Out("Alpha", PinType::Float) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) };
			n.Properties["Mode"] = "RGB";
		});
		sep.Enums = { { "Mode", { "RGB", "HSV" } } };
		auto& comb = reg(CombineColor, "Combine Color", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { F("Red", 0.0f, 0.0f, 1.0f), F("Green", 0.0f, 0.0f, 1.0f), F("Blue", 0.0f, 0.0f, 1.0f) };
			n.Properties["Mode"] = "RGB";
		});
		comb.Enums = { { "Mode", { "RGB", "HSV" } } };
		reg(SeparateXYZ, "Separate XYZ", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("X", PinType::Float), Out("Y", PinType::Float), Out("Z", PinType::Float) };
			n.Inputs = { V("Vector") };
		});
		reg(CombineXYZ, "Combine XYZ", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Vector", PinType::Vec3) };
			n.Inputs = { F("X", 0.0f), F("Y", 0.0f), F("Z", 0.0f) };
		});
		reg(RGBToBW, "RGB to BW", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Val", PinType::Float) };
			n.Inputs = { C("Color", glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)) };
		});

		reg(BlackbodyNode, "Blackbody", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { F("Temperature", 1500.0f, 800.0f, 12000.0f) };
		});
		reg(FloatCurveNode, "Float Curve", "Converter", kConverter, 240.0f, [](Node& n) {
			n.Outputs = { Out("Value", PinType::Float) };
			n.Inputs = { F("Factor", 1.0f, 0.0f, 1.0f), F("Value", 1.0f) };
			n.Properties["Curve V"] = "0,0;1,1";
			n.Properties["Channel"] = "V";
		});
		reg(ShaderToRGB, "Shader to RGB", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Alpha", PinType::Float) };
			n.Inputs = { Implicit("Shader", PinType::Shader) };
		}).Description = "EEVEE: evaluates the lighting of a shader and returns it as a color (toon / NPR). The material renders in the forward pass";
		reg(WavelengthNode, "Wavelength", "Converter", kConverter, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { F("Wavelength", 500.0f, 380.0f, 780.0f) };
		});
	}

}
