#include "stpch.h"
#include "GroundMaterial.h"

#include "MaterialAsset.h"
#include "MaterialGraph.h"

namespace Lunex {

	using namespace Graph;
	using namespace MaterialGraph;

	void SetGroundLook(MaterialAsset& material, const GroundLook& look) {
		if (!material.GetNodeGraph()) return;
		const std::pair<const char*, glm::vec4> values[] = {
			{ "Color", glm::vec4(look.Color, 1.0f) }, { "Packed Color", glm::vec4(look.PackedColor, 1.0f) }, { "Glow", glm::vec4(look.Glow) }, { "Grain Scale", glm::vec4(0.5f / std::max(look.Grain, 1e-3f)) },
			{ "Grain Height", glm::vec4(look.Grain * 0.6f) }, { "Lump Scale", glm::vec4(0.8f / std::max(look.Lumps, 2e-3f)) }, { "Lump Height", glm::vec4(look.Lumps * 0.8f) }, { "Sparkle", glm::vec4(look.Sparkle * 0.6f) }, { "Roughness", glm::vec4(look.Roughness) },
		};
		for (auto& node : material.GetNodeGraph()->GetNodes()) {
			if (node.TypeName != RGBNode && node.TypeName != ValueNode) continue;
			for (const auto& [name, value] : values) if (node.Properties["Name"] == name) node.Value = value;
		}
		material.RebuildGraph();
	}

	Ref<MaterialAsset> CreateGroundMaterial(const GroundLook& look, const std::string& surface) {
		auto graph = std::make_shared<NodeGraph>(&GetRegistry());
		const auto add = [&](const char* type, float x, float y) { return graph->AddNode(type, { x, y })->NodeID; };
		const auto get = [&](ID id) -> Node& { return *graph->FindNode(id); };
		const auto link = [&](ID from, const char* output, ID to, const char* input) { graph->Connect(get(from).FindOutput(output)->PinID, get(to).FindInput(input)->PinID); };
		const auto set = [&](ID node, const char* input, float v) { get(node).FindInput(input)->DefaultValue = glm::vec4(v); };
		// (colours and values go to the shader as parameters)
		const auto color = [&](const char* name, float x, float y) { const ID n = add(RGBNode, x, y); get(n).Properties["Name"] = name; return n; };
		const auto value = [&](const char* name, float x, float y) { const ID n = add(ValueNode, x, y); get(n).Properties["Name"] = name; return n; };
		const auto math = [&](const char* operation, float x, float y) { const ID n = add(MathNode, x, y); get(n).Properties["Operation"] = operation; return n; };

		const ID output = add(MaterialOutput, 700.0f, 0.0f), bsdf = add(PrincipledBSDF, 380.0f, 0.0f);
		link(bsdf, "BSDF", output, "Surface");
		const ID attribute = add(ColorAttributeNode, -1100.0f, 0.0f), print = add(SeparateColor, -900.0f, 0.0f), coords = add(TexCoordNode, -1300.0f, 400.0f);
		link(attribute, "Color", print, "Color");

		// Its colour: uneven, and another where it is packed
		const ID patches = add(NoiseTexture, -900.0f, 200.0f);
		link(coords, "UV", patches, "Vector");
		set(patches, "Scale", 0.9f);
		set(patches, "Detail", 4.0f);
		const ID some = math("Multiply", -660.0f, 200.0f);
		link(patches, "Fac", some, "A");
		set(some, "B", 0.35f);
		const ID packed = math("Maximum", -460.0f, 60.0f);
		link(some, "Value", packed, "A");
		link(print, "Red", packed, "B");
		const ID mix = add(MixNode, -200.0f, 0.0f);
		link(packed, "Value", mix, "Factor");
		link(color("Color", -460.0f, -260.0f), "Color", mix, "A");
		link(color("Packed Color", -460.0f, -120.0f), "Color", mix, "B");
		link(mix, "Result", bsdf, "Base Color");
		link(mix, "Result", bsdf, "Subsurface Color");
		link(value("Glow", -200.0f, 200.0f), "Value", bsdf, "Subsurface Weight");
		// (ice takes red light first, so blue goes further into it)
		get(bsdf).FindInput("Subsurface Radius")->DefaultValue = glm::vec4(0.6f, 0.8f, 1.0f, 0.0f);
		set(bsdf, "Subsurface Scale", 0.02f);

		// Small bumps, fewer where it is packed
		const ID scale = value("Grain Scale", -1100.0f, 520.0f);
		const ID bumps = add(NoiseTexture, -900.0f, 480.0f);
		link(coords, "UV", bumps, "Vector");
		link(scale, "Value", bumps, "Scale");
		set(bumps, "Detail", 3.0f);
		const ID bump = add(BumpNode, 60.0f, 420.0f), loose = math("Subtract", -460.0f, 420.0f), strength = math("Multiply", -200.0f, 420.0f);
		set(loose, "A", 1.25f);
		link(print, "Red", loose, "B");
		link(loose, "Value", strength, "A");
		set(strength, "B", 0.55f);
		link(strength, "Value", bump, "Strength");
		link(value("Grain Height", -200.0f, 560.0f), "Value", bump, "Distance");
		link(bumps, "Fac", bump, "Height");

		// Where it is stirred up, it is all lumps: round ones with dark between them
		const ID lumps = add(VoronoiTexture, -900.0f, 1000.0f), dome = math("Subtract", -660.0f, 1000.0f), lumpy = add(BumpNode, 220.0f, 560.0f), much = math("Multiply", -200.0f, 1000.0f);
		link(coords, "UV", lumps, "Vector");
		link(value("Lump Scale", -1100.0f, 1040.0f), "Value", lumps, "Scale");
		set(dome, "A", 1.0f);
		link(lumps, "Distance", dome, "B");
		link(attribute, "Alpha", much, "A");
		set(much, "B", 0.55f);
		link(much, "Value", lumpy, "Strength");
		link(value("Lump Height", -200.0f, 1120.0f), "Value", lumpy, "Distance");
		link(dome, "Value", lumpy, "Height");
		link(bump, "Normal", lumpy, "Normal");
		link(lumpy, "Normal", bsdf, "Normal");

		// Some of its grains shine
		const ID grains = add(VoronoiTexture, -900.0f, 760.0f), pick = add(SeparateColor, -660.0f, 760.0f), shines = math("Greater Than", -460.0f, 760.0f);
		link(coords, "UV", grains, "Vector");
		set(grains, "Scale", 220.0f);
		link(grains, "Color", pick, "Color");
		link(pick, "Red", shines, "A");
		set(shines, "B", 0.965f);
		const ID shine = math("Multiply", -200.0f, 760.0f), rough = math("Subtract", 60.0f, 700.0f);
		link(shines, "Value", shine, "A");
		link(value("Sparkle", -460.0f, 900.0f), "Value", shine, "B");
		link(value("Roughness", -200.0f, 640.0f), "Value", rough, "A");
		link(shine, "Value", rough, "B");
		link(rough, "Value", bsdf, "Roughness");

		auto material = CreateRef<MaterialAsset>("Loose Ground");
		material->SetNodeGraph(graph);
		material->SetUseNodeGraph(true);
		material->SetSurface(surface);
		SetGroundLook(*material, look);
		return material;
	}

}
