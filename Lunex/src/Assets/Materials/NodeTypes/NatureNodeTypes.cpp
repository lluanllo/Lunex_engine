#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"
#include "Nature/Scan.h"

// What things of nature are covered with. They read what the Nature tool leaves in the vertices, and work on any mesh with
// its UVs across and along (Lunex-Editor/assets/shaders/material_graph/nature.glsl)

namespace Lunex::MaterialGraph::NodeTypes {

	namespace { const glm::vec4 kNature(0.16f, 0.36f, 0.22f, 1.0f); }

	void RegisterNatureNodeTypes(NodeTypeRegistrar& reg) {
		auto& surface = reg(NatureSurfaceNode, "Nature Surface", "Nature", kNature, 190.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Roughness", PinType::Float), Out("Height", PinType::Float), Out("Alpha", PinType::Float),
				Out("Marks", PinType::Float), Out("Edge", PinType::Float), Out("Light", PinType::Float) };
			n.Inputs = { C("Color", glm::vec4(0.16f, 0.105f, 0.065f, 1.0f)), C("Second", glm::vec4(0.17f, 0.24f, 0.04f, 1.0f)), C("Inside", glm::vec4(0.42f, 0.27f, 0.14f, 1.0f)), C("Vein", glm::vec4(0.25f, 0.75f, 1.0f, 1.0f)),
				F("Size", 1.0f, 0.05f, 10.0f), F("Needles", 14.0f, 2.0f, 60.0f), F("Roughness", 0.8f, 0.0f, 1.0f) };
			n.Properties["Pattern"] = "Bark";
		});
		surface.Enums = { { "Pattern", { "Bark", "Smooth Bark", "Wood", "Cut Wood", "Leaf", "Petal", "Needles", "Flesh", "Gills", "Stone", "Layered Stone", "Crystal", "Ore", "Bands", "Lichen" } } };
		surface.PinVisible = [](const Node& n, const Pin& p) {
			const std::string pattern = Prop(n, "Pattern", "Bark");
			const bool stone = pattern == "Stone" || pattern == "Layered Stone";
			if (p.Name == "Needles") return pattern == "Needles";
			if (p.Name == "Vein") return stone;
			if (p.Name == "Second") return pattern == "Leaf" || pattern == "Petal" || pattern == "Needles" || pattern == "Flesh" || pattern == "Crystal" || pattern == "Bands" || pattern == "Lichen";
			if (p.Name == "Inside") return stone || pattern == "Bark" || pattern == "Smooth Bark" || pattern == "Wood" || pattern == "Cut Wood" || pattern == "Gills" || pattern == "Ore" || pattern == "Bands" || pattern == "Lichen";
			return true;
		};
		surface.Description = "Bark, leaves, stone, crystal... Height is in meters (a Bump with Distance 1). Marks: its veins, cracks or spots. Light: how much light gets there, for Ambient Occlusion";

		auto& scan = reg(NatureScanNode, "Nature Scan", "Nature", kNature, 230.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Roughness", PinType::Float), Out("Normal", PinType::Vec3), Out("Height", PinType::Float), Out("Alpha", PinType::Float),
				Out("Marks", PinType::Float), Out("Edge", PinType::Float), Out("Light", PinType::Float) };
			n.Inputs = { C("Color", glm::vec4(0.16f, 0.12f, 0.08f, 1.0f)), C("Second", glm::vec4(0.2f, 0.16f, 0.1f, 1.0f)), C("Vein", glm::vec4(0.25f, 0.75f, 1.0f, 1.0f)),
				F("Tint", 0.0f, 0.0f, 1.0f), F("Size", 1.0f, 0.05f, 10.0f), F("Relief", 1.0f, 0.0f, 3.0f), F("Roughness", 1.0f, 0.0f, 2.0f) };
			n.Properties["Scan"] = "assets/nature/OakBark";
			n.Properties["Mapping"] = "Around";
		});
		std::vector<std::string> scans = Nature::EngineScans(true);
		for (std::string& one : Nature::EngineScans(false)) scans.push_back(std::move(one));
		scan.Enums = { { "Scan", std::move(scans) }, { "Mapping", { "Around", "From Three Sides" } } };
		scan.PinVisible = [](const Node& n, const Pin& p) {
			const bool sides = Prop(n, "Mapping", "Around") == "From Three Sides";
			return p.Name == "Size" || p.Name == "Vein" ? sides : true;
		};
		scan.Description = "A photograph of bark, stone, leaves or petals with its relief. Tint: from its own colours to the ones given, with its light and dark. Around: by the image coordinates, as the Nature tool leaves them; From Three Sides: in meters, for rocks";

		reg(NatureGrowthNode, "Nature Growth", "Nature", kNature, 180.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Roughness", PinType::Float), Out("Height", PinType::Float), Out("Amount", PinType::Float) };
			n.Inputs = { C("Base", glm::vec4(0.23f, 0.22f, 0.2f, 1.0f)), F("Base Roughness", 0.8f, 0.0f, 1.0f), F("Base Height", 0.0f, 0.0f, 0.0f), C("Color", glm::vec4(0.1f, 0.13f, 0.04f, 1.0f)),
				F("Amount", 0.4f, 0.0f, 1.0f), F("Size", 1.0f, 0.05f, 10.0f), F("Roughness", 0.95f, 0.0f, 1.0f) };
		}).Description = "Moss, lichen or snow over another surface: where it looks at the sky, and in its hollows";

		auto& glow = reg(NatureGlowNode, "Nature Glow", "Nature", kNature, 180.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Strength", PinType::Float) };
			n.Inputs = { C("Color", glm::vec4(0.25f, 0.75f, 1.0f, 1.0f)), F("Strength", 5.0f, 0.0f, 60.0f), F("Pulse", 0.0f, 0.0f, 4.0f), F("Size", 1.0f, 0.05f, 10.0f),
				Implicit("Marks", PinType::Float), Implicit("Edge", PinType::Float) };
			n.Properties["Where"] = "Everywhere";
			n.Properties["Of"] = "Leaf";
		});
		glow.Enums = { { "Where", { "Everywhere", "Tips", "Veins", "Spots", "Edges" } }, { "Of", { "Leaf", "Stem" } } };
		glow.PinVisible = [](const Node& n, const Pin& p) {
			const std::string where = Prop(n, "Where", "Everywhere");
			if (p.Name == "Marks") return where == "Veins";
			if (p.Name == "Edge") return where == "Edges";
			return true;
		};
		glow.Description = "Light of its own, in the veins, the tips, spots or edges, that may beat. Marks and Edge come from a Nature Surface. Of: how the mesh says where its tip is";
	}

}
