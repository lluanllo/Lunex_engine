#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Input nodes: values, colours, texture coordinates, geometry, camera, light path...

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterInputNodeTypes(NodeTypeRegistrar& reg) {
		reg(TexCoordNode, "Texture Coordinate", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Generated", PinType::Vec3), Out("Normal", PinType::Vec3), Out("UV", PinType::Vec3), Out("Object", PinType::Vec3),
				Out("Camera", PinType::Vec3), Out("Window", PinType::Vec3), Out("Reflection", PinType::Vec3) };
		});
		reg(GeometryNode, "Geometry", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("Position", PinType::Vec3), Out("Normal", PinType::Vec3), Out("Tangent", PinType::Vec3), Out("True Normal", PinType::Vec3),
				Out("Incoming", PinType::Vec3), Out("Parametric", PinType::Vec3), Out("Backfacing", PinType::Float), Out("Pointiness", PinType::Float),
				Out("Random Per Island", PinType::Float) };
		});
		reg(ValueNode, "Value", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Value", PinType::Float) };
			n.Value = glm::vec4(0.5f);
			n.Properties["Name"] = "";
		}).Description = "Constant. Give it a Name to edit it per entity from scripts.";
		reg(RGBNode, "RGB", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Value = glm::vec4(0.5f, 0.5f, 0.5f, 1.0f);
			n.Properties["Name"] = "";
		}).Description = "Constant color. Give it a Name to edit it per entity from scripts.";
		reg(FresnelNode, "Fresnel", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Fac", PinType::Float) };
			n.Inputs = { F("IOR", 1.5f, 1.0f, 3.0f), Implicit("Normal", PinType::Vec3) };
		});
		reg(LayerWeight, "Layer Weight", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Fresnel", PinType::Float), Out("Facing", PinType::Float) };
			n.Inputs = { F("Blend", 0.5f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3) };
		});
		reg(TimeNode, "Time", "Input", kInput, 140.0f, [](Node& n) {
			n.Outputs = { Out("Seconds", PinType::Float) };
		}).Description = "Elapsed time in seconds (animated materials)";
		auto& ao = reg(AmbientOcclusionNode, "Ambient Occlusion", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("AO", PinType::Float) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), F("Distance", 1.0f), Implicit("Normal", PinType::Vec3) };
			n.Properties["Inside"] = "0";
			n.Properties["Only Local"] = "0";
		});
		ao.Toggles = { "Inside", "Only Local" };
		ao.Description = "Ray traced in the path tracer; AO output = 1 in the raster engine";
		auto& attr = reg(AttributeNode, "Attribute", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Vector", PinType::Vec3), Out("Fac", PinType::Float), Out("Alpha", PinType::Float) };
			n.Properties["Name"] = "UVMap";
			n.Properties["Type"] = "Geometry";
		});
		attr.Enums = { { "Type", { "Geometry", "Object", "Instancer", "View Layer" } } };
		attr.Description = "Supported names: UVMap / uv (first UV set), UVMap.001 / uv1 (second), color / col (vertex color), position, normal";
		reg(BevelNode, "Bevel", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Normal", PinType::Vec3) };
			n.Inputs = { F("Radius", 0.05f), Implicit("Normal", PinType::Vec3) };
			n.Properties["Samples"] = "4";
		});
		reg(CameraDataNode, "Camera Data", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("View Vector", PinType::Vec3), Out("View Z Depth", PinType::Float), Out("View Distance", PinType::Float),
				Out("Camera Position", PinType::Vec3), Out("Camera Forward", PinType::Vec3) };
		});
		reg(ColorAttributeNode, "Color Attribute", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Alpha", PinType::Float) };
			n.Properties["Layer"] = "";
		}).Description = "The mesh's vertex colors (white where it has none)";
		reg(CurvesInfoNode, "Curves Info", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Is Strand", PinType::Float), Out("Intercept", PinType::Float), Out("Length", PinType::Float), Out("Thickness", PinType::Float),
				Out("Tangent Normal", PinType::Vec3), Out("Random", PinType::Float) };
		});
		reg(LightPathNode, "Light Path", "Input", kInput, 170.0f, [](Node& n) {
			n.Outputs = { Out("Is Camera Ray", PinType::Float), Out("Is Shadow Ray", PinType::Float), Out("Is Diffuse Ray", PinType::Float),
				Out("Is Glossy Ray", PinType::Float), Out("Is Singular Ray", PinType::Float), Out("Is Reflection Ray", PinType::Float),
				Out("Is Transmission Ray", PinType::Float), Out("Ray Length", PinType::Float), Out("Ray Depth", PinType::Float),
				Out("Diffuse Depth", PinType::Float), Out("Glossy Depth", PinType::Float), Out("Transparent Depth", PinType::Float),
				Out("Transmission Depth", PinType::Float) };
		}).Description = "What kind of ray hit the surface. Raster engine: only camera rays (Is Camera Ray = 1)";
		reg(ObjectInfoNode, "Object Info", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("Location", PinType::Vec3), Out("Color", PinType::Color), Out("Alpha", PinType::Float), Out("Object Index", PinType::Float),
				Out("Material Index", PinType::Float), Out("Random", PinType::Float), Out("Scale", PinType::Vec3) };
		});
		reg(ParticleInfoNode, "Particle Info", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Index", PinType::Float), Out("Random", PinType::Float), Out("Age", PinType::Float), Out("Lifetime", PinType::Float),
				Out("Location", PinType::Vec3), Out("Size", PinType::Float), Out("Velocity", PinType::Vec3), Out("Angular Velocity", PinType::Vec3) };
		});
		reg(PointInfoNode, "Point Info", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Position", PinType::Vec3), Out("Radius", PinType::Float), Out("Random", PinType::Float) };
		});
		auto& tangent = reg(TangentNode, "Tangent", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Tangent", PinType::Vec3) };
			n.Properties["Direction Type"] = "UV Map";
			n.Properties["Axis"] = "Z";
		});
		tangent.Enums = { { "Direction Type", { "Radial", "UV Map" } }, { "Axis", { "X", "Y", "Z" } } };
		auto& uvMap = reg(UVMapNode, "UV Map", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("UV", PinType::Vec3) };
			n.Properties["UV Map"] = "";
			n.Properties["From Instancer"] = "0";
		});
		uvMap.Toggles = { "From Instancer" };
		uvMap.Description = "UV Map: empty or UVMap = the first UV set, UVMap.001 or uv1 = the second (glTF TEXCOORD_1)";
		reg(VolumeInfoNode, "Volume Info", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Density", PinType::Float), Out("Flame", PinType::Float), Out("Temperature", PinType::Float) };
		});
		reg(WireframeNode, "Wireframe", "Input", kInput, 150.0f, [](Node& n) {
			n.Outputs = { Out("Fac", PinType::Float) };
			n.Inputs = { F("Size", 0.01f) };
			n.Properties["Pixel Size"] = "0";
		}).Toggles = { "Pixel Size" };
		reg(ScreenPositionNode, "Screen Position", "Input", kInput, 160.0f, [](Node& n) {
			n.Outputs = { Out("Screen UV", PinType::Vec3), Out("Pixel", PinType::Vec3), Out("Centered", PinType::Vec3), Out("Depth", PinType::Float) };
		}).Description = "Position of the pixel on screen: 0..1 UV, pixel coordinates, -1..1 around the center, view depth";

		const_cast<NodeTypeInfo*>(reg.Registry().Get(BevelNode))->Numbers = { { "Samples", 2.0f, 128.0f, true } };
	}

}
