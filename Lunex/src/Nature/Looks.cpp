#include "stpch.h"
#include "Looks.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Project/Project.h"
#include "Scan.h"
#include "Solid.h"

namespace Lunex::Nature {

	using namespace Graph;
	using namespace MaterialGraph;

	namespace {
		const char* PatternName(Pattern pattern, Skin skin, Kind kind) {
			if (skin == Skin::Bare) return "Wood";
			if (skin == Skin::Inside) return kind == Kind::Stem ? "Cut Wood" : kind == Kind::Plate ? "Wood" : "Gills";
			switch (pattern) {
				case Pattern::Bark: return "Bark";
				case Pattern::SmoothBark: return "Smooth Bark";
				case Pattern::Wood: return "Wood";
				case Pattern::Leaf: return "Leaf";
				case Pattern::Petal: return "Petal";
				case Pattern::Flesh: return "Flesh";
				case Pattern::Stone: return "Stone";
				case Pattern::Layers: return "Layered Stone";
				case Pattern::Crystal: return "Crystal";
				case Pattern::Ore: return "Ore";
				case Pattern::Bands: return "Bands";
				case Pattern::Lichen: return "Lichen";
				default: return "Needles";
			}
		}
	}

	void SetLook(MaterialAsset& material, const Part& part, Skin skin) {
		auto graph = std::make_shared<NodeGraph>(&GetRegistry());
		const auto add = [&](const char* type, float x, float y) { return graph->AddNode(type, { x, y })->NodeID; };
		const auto get = [&](ID id) -> Node& { return *graph->FindNode(id); };
		const auto link = [&](ID from, const char* output, ID to, const char* input) { graph->Connect(get(from).FindOutput(output)->PinID, get(to).FindInput(input)->PinID); };
		const auto number = [&](ID node, const char* input, float v) { get(node).FindInput(input)->DefaultValue = glm::vec4(v); };
		const auto color = [&](ID node, const char* input, const glm::vec3& c) { get(node).FindInput(input)->DefaultValue = glm::vec4(c, 1.0f); };

		const Pattern pattern = part.As<Pattern>(P::Pattern);
		const bool inside = skin != Skin::Outside, thin = part.Is == Kind::Leaf || part.Is == Kind::Body;
		const std::shared_ptr<const Scan> scan = inside || part.Scan.empty() ? nullptr : OpenScan(part.Scan, Project::ResolveAssetPath(part.Scan));
		const bool photo = scan && (part.Is != Kind::Crystal) && scan->Skin != (part.Is == Kind::Leaf), needles = photo ? scan->Mask : pattern == Pattern::Needles && !inside;
		const float size = part.Get(P::PatternSize), rough = part.Get(P::Roughness), translucent = inside && part.Is == Kind::Stem ? 0.0f : part.Get(P::Translucent);

		const ID output = add(MaterialOutput, 900.0f, 0.0f), bsdf = add(PrincipledBSDF, 380.0f, 0.0f), surface = add(photo ? NatureScanNode : NatureSurfaceNode, -500.0f, 0.0f);
		color(surface, "Color", skin == Skin::Bare ? part.Colors[2] * 0.42f : part.Colors[0]); color(surface, "Second", part.Colors[1]); color(surface, "Vein", part.Colors[3]);
		if (photo) {
			get(surface).Properties["Scan"] = part.Scan;
			get(surface).Properties["Mapping"] = part.Is == Kind::Stem || part.Is == Kind::Leaf ? "Around" : "From Three Sides";
			number(surface, "Tint", part.Get(P::Tint)); number(surface, "Size", size); number(surface, "Relief", part.Get(P::Relief));
			number(surface, "Roughness", rough / Info(P::Roughness).Default);   // (what the part usually has leaves the photograph as it is)
		}
		else {
			get(surface).Properties["Pattern"] = PatternName(pattern, skin, part.Is);
			color(surface, "Inside", part.Colors[2]);
			number(surface, "Size", size); number(surface, "Roughness", rough); number(surface, "Needles", part.Get(P::Lobes));
		}

		ID last = surface;
		if (part.Get(P::Growth) > 0.0f && Info(P::Growth).For(part.Is) && !inside) {
			last = add(NatureGrowthNode, -240.0f, 0.0f);
			link(surface, "Color", last, "Base"); link(surface, "Roughness", last, "Base Roughness"); link(surface, "Height", last, "Base Height");
			color(last, "Color", part.Colors[1]);
			// (moss of a photograph over the photograph of a bark or a stone)
			if (photo && OpenScan(kMossScan, Project::ResolveAssetPath(kMossScan))) {
				const ID green = add(NatureScanNode, -500.0f, 420.0f);
				get(green).Properties["Scan"] = kMossScan;
				get(green).Properties["Mapping"] = "From Three Sides";
				color(green, "Color", part.Colors[1]); color(green, "Second", part.Colors[1]);
				number(green, "Tint", 0.7f);
				link(green, "Color", last, "Color");
			}
			number(last, "Amount", part.Get(P::Growth)); number(last, "Size", size);
		}
		// The other face: the felt under a leaf, the pale back of a hanging lichen
		const bool tuft = part.Is == Kind::Lichen && part.Int(P::LichenForm) == 2;
		const float under = part.Is == Kind::Leaf ? part.Get(P::Underside) : tuft ? 0.7f : 0.0f;
		ID colored = last, shine = last;
		const char* colorOut = "Color";
		const char* roughOut = "Roughness";
		if (under > 0.0f) {
			const ID faces = add(GeometryNode, -240.0f, -420.0f), much = add(MixNode, -20.0f, -320.0f), rougher = add(MixNode, -20.0f, -120.0f), factor = add(MixNode, -140.0f, -420.0f);
			get(factor).Properties["Data Type"] = "Float";
			number(factor, "A Float", 0.0f); number(factor, "B Float", under);
			link(faces, "Backfacing", factor, "Factor");
			link(factor, "Result Float", much, "Factor");
			link(last, "Color", much, "A");
			color(much, "B", part.Colors[2]);
			get(rougher).Properties["Data Type"] = "Float";
			link(factor, "Result Float", rougher, "Factor");
			link(last, "Roughness", rougher, "A Float");
			number(rougher, "B Float", part.Is == Kind::Leaf ? part.Get(P::UnderRough) : rough);
			colored = much; colorOut = "Result";
			shine = rougher; roughOut = "Result Float";
		}
		link(colored, colorOut, bsdf, "Base Color");
		link(shine, roughOut, bsdf, "Roughness");
		link(surface, "Light", bsdf, "Ambient Occlusion");
		if (!photo && part.Get(P::Silk) > 0.0f) number(bsdf, "Anisotropic", part.Get(P::Silk));
		if (photo && last == surface) link(surface, "Normal", bsdf, "Normal");
		else if (part.Get(P::Relief) > 0.0f && !needles && (photo || pattern != Pattern::Crystal)) {
			const ID bump = add(BumpNode, 80.0f, 320.0f);
			link(last, "Height", bump, "Height");
			number(bump, "Strength", 1.0f); number(bump, "Distance", part.Get(P::Relief));
			if (photo) { link(surface, "Normal", bump, "Normal"); number(bump, "Strength", 0.5f); }
			link(bump, "Normal", bsdf, "Normal");
		}
		// (light goes through: what is behind is seen in it, more at its tip than at its milky root)
		if (!photo && pattern == Pattern::Crystal && translucent > 0.0f) { number(bsdf, "Transmission Weight", translucent); number(bsdf, "IOR", 1.55f); }
		if (!photo && pattern == Pattern::Ore && !inside) number(bsdf, "Metallic", 1.0f);
		if (!photo && (pattern == Pattern::Flesh || pattern == Pattern::Crystal)) { number(bsdf, "Coat Weight", pattern == Pattern::Crystal ? 0.6f : 0.25f); number(bsdf, "Coat Roughness", 0.12f); }
		if (needles) { link(surface, "Alpha", bsdf, "Alpha"); get(output).Properties["Render Method"] = "Dithered"; }

		if (part.Get(P::Glow) > 0.0f && !(inside && part.Is == Kind::Stem)) {
			const ID glow = add(NatureGlowNode, 80.0f, -260.0f);
			constexpr const char* where[] = { "Everywhere", "Tips", "Veins", "Spots", "Edges" };
			const GlowAt at = part.As<GlowAt>(P::GlowAt);
			get(glow).Properties["Where"] = where[static_cast<int>(at)];
			get(glow).Properties["Of"] = part.Is == Kind::Stem ? "Stem" : "Leaf";
			color(glow, "Color", part.Colors[3]);
			number(glow, "Strength", part.Get(P::Glow)); number(glow, "Pulse", part.Get(P::Pulse)); number(glow, "Size", size);
			// (the veins of leaves, rocks and gills are where they are drawn; on the rest they are lines of their own)
			if (at == GlowAt::Veins && (part.Is == Kind::Leaf && !photo || part.Is == Kind::Rock || inside || !photo && pattern == Pattern::Crystal)) link(surface, "Marks", glow, "Marks");
			if (at == GlowAt::Edges) link(surface, "Edge", glow, "Edge");
			link(glow, "Color", bsdf, "Emission Color");
			link(glow, "Strength", bsdf, "Emission Strength");
		}
		if (translucent > 0.0f && (thin || part.Is == Kind::Stem)) {
			const ID through = add(TranslucentBSDF, 380.0f, 420.0f), mix = add(MixShader, 660.0f, 0.0f);
			link(colored, colorOut, through, "Color");
			number(mix, "Fac", translucent * 0.6f);
			link(bsdf, "BSDF", mix, "Shader A"); link(through, "BSDF", mix, "Shader B");
			link(mix, "Shader", output, "Surface");
		}
		else link(bsdf, "BSDF", output, "Surface");

		material.SetNodeGraph(graph);
		material.SetUseNodeGraph(true);
		material.RebuildGraph();
	}

	Ref<MaterialAsset> MaterialOf(const Part& part, Skin skin) {
		if (part.Is == Kind::Model && part.Material.empty()) {
			const std::shared_ptr<const Solid> solid = FindSolid(part.Mesh);
			const size_t slot = static_cast<size_t>(SlotOf(skin));
			return solid && slot < solid->Slots.size() ? solid->Slots[slot].Material : nullptr;
		}
		if (!part.Material.empty() && (skin == Skin::Outside || skin >= Skin::Slots)) {
			std::error_code ec;
			if (const auto path = Project::ResolveAssetPath(part.Material); std::filesystem::is_regular_file(path, ec))
				if (auto material = MaterialRegistry::Get().LoadMaterial(path)) return material;
		}
		auto material = CreateRef<MaterialAsset>(part.Name + (skin == Skin::Inside ? " Inside" : skin == Skin::Bare ? " Wood" : ""));
		SetLook(*material, part, skin);
		return material;
	}

}
