#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Vector nodes: Mapping, Normal Map, Bump, Vector Math, rotations, displacement...

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterVectorNodeTypes(NodeTypeRegistrar& reg) {
		auto& mapping = reg(MappingNode, "Mapping", "Vector", kVector, 170.0f, [](Node& n) {
			n.Outputs = { Out("Vector", PinType::Vec3) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), V("Location"), V("Rotation"), V("Scale", glm::vec3(1.0f)) };
			n.Properties["Type"] = "Point";
		});
		mapping.Enums = { { "Type", { "Point", "Texture", "Vector", "Normal" } } };
		reg(NormalMapNode, "Normal Map", "Vector", kVector, 160.0f, [](Node& n) {
			n.Outputs = { Out("Normal", PinType::Vec3) };
			n.Inputs = { F("Strength", 1.0f, 0.0f, 10.0f), C("Color", glm::vec4(0.5f, 0.5f, 1.0f, 1.0f)) };
		});
		auto& bump = reg(BumpNode, "Bump", "Vector", kVector, 160.0f, [](Node& n) {
			n.Outputs = { Out("Normal", PinType::Vec3) };
			n.Inputs = { F("Strength", 1.0f, 0.0f, 1.0f), F("Distance", 1.0f), F("Height", 1.0f), Implicit("Normal", PinType::Vec3) };
			n.Properties["Invert"] = "0";
		});
		bump.Toggles = { "Invert" };
		auto& vmath = reg(VectorMathNode, "Vector Math", "Vector", kVector, 160.0f, [](Node& n) {
			n.Outputs = { Out("Vector", PinType::Vec3), Out("Value", PinType::Float) };
			n.Inputs = { V("A"), V("B"), V("C"), F("Scale", 1.0f) };
			n.Properties["Operation"] = "Add";
		});
		vmath.Enums = { { "Operation", { "Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Cross Product", "Project", "Reflect",
			"Dot Product", "Distance", "Length", "Scale", "Normalize", "Absolute", "Minimum", "Maximum", "Floor", "Ceil",
			"Fraction", "Modulo", "Snap", "Sine", "Cosine", "Tangent" } } };
		vmath.PinVisible = [](const Node& n, const Pin& p) {
			const std::string op = Prop(n, "Operation", "Add");
			const bool unary = op == "Length" || op == "Normalize" || op == "Absolute" || op == "Floor" || op == "Ceil" ||
				op == "Fraction" || op == "Sine" || op == "Cosine" || op == "Tangent" || op == "Scale";
			if (p.Name == "A") return true;
			if (p.Name == "B") return !unary;
			if (p.Name == "C") return op == "Multiply Add";
			if (p.Name == "Scale") return op == "Scale";
			if (p.Name == "Value") return op == "Dot Product" || op == "Distance" || op == "Length";
			if (p.Name == "Vector") return !(op == "Dot Product" || op == "Distance" || op == "Length");
			return true;
		};

		auto& disp = reg(DisplacementNode, "Displacement", "Vector", kVector, 160.0f, [](Node& n) {
			n.Outputs = { Out("Displacement", PinType::Vec3) };
			n.Inputs = { F("Height", 0.0f), F("Midlevel", 0.5f), F("Scale", 1.0f), Implicit("Normal", PinType::Vec3) };
			n.Properties["Space"] = "Object";
		});
		disp.Enums = { { "Space", { "Object", "World" } } };
		disp.Description = "Connect to Material Output > Displacement (applied as bump in the raster engine, like EEVEE)";
		auto& vdisp = reg(VectorDisplacementNode, "Vector Displacement", "Vector", kVector, 170.0f, [](Node& n) {
			n.Outputs = { Out("Displacement", PinType::Vec3) };
			n.Inputs = { C("Vector", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), F("Midlevel", 0.0f), F("Scale", 1.0f) };
			n.Properties["Space"] = "Tangent";
		});
		vdisp.Enums = { { "Space", { "Tangent", "Object", "World" } } };
		reg(NormalNode, "Normal", "Vector", kVector, 150.0f, [](Node& n) {
			n.Outputs = { Out("Normal", PinType::Vec3), Out("Dot", PinType::Float) };
			n.Inputs = { V("Normal", glm::vec3(0.0f, 0.0f, 1.0f)) };
			n.Value = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
		}).Description = "Normal output = the direction set in the node; Dot = dot(input, direction)";
		reg(VectorCurvesNode, "Vector Curves", "Vector", kVector, 240.0f, [](Node& n) {
			n.Outputs = { Out("Vector", PinType::Vec3) };
			n.Inputs = { F("Fac", 1.0f, 0.0f, 1.0f), V("Vector") };
			n.Properties["Curve X"] = "-1,-1;1,1";
			n.Properties["Curve Y"] = "-1,-1;1,1";
			n.Properties["Curve Z"] = "-1,-1;1,1";
			n.Properties["Channel"] = "X";
		});
		auto& vrot = reg(VectorRotateNode, "Vector Rotate", "Vector", kVector, 170.0f, [](Node& n) {
			n.Outputs = { Out("Vector", PinType::Vec3) };
			n.Inputs = { V("Vector"), V("Center"), V("Axis", glm::vec3(0.0f, 0.0f, 1.0f)), F("Angle", 0.0f), V("Rotation") };
			n.Properties["Type"] = "Axis Angle";
			n.Properties["Invert"] = "0";
		});
		vrot.Enums = { { "Type", { "Axis Angle", "X Axis", "Y Axis", "Z Axis", "Euler" } } };
		vrot.Toggles = { "Invert" };
		vrot.PinVisible = [](const Node& n, const Pin& p) {
			const std::string t = Prop(n, "Type", "Axis Angle");
			if (p.Name == "Axis") return t == "Axis Angle";
			if (p.Name == "Angle") return t != "Euler";
			if (p.Name == "Rotation") return t == "Euler";
			return true;
		};
		auto& vxf = reg(VectorTransformNode, "Vector Transform", "Vector", kVector, 170.0f, [](Node& n) {
			n.Outputs = { Out("Vector", PinType::Vec3) };
			n.Inputs = { V("Vector", glm::vec3(0.5f)) };
			n.Properties["Type"] = "Vector";
			n.Properties["Convert From"] = "World";
			n.Properties["Convert To"] = "Object";
		});
		vxf.Enums = { { "Type", { "Point", "Vector", "Normal" } }, { "Convert From", { "World", "Object", "Camera" } }, { "Convert To", { "World", "Object", "Camera" } } };
	}

}
