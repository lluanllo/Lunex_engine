#include "stpch.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Nature/Scan.h"
#include "Project/Project.h"

// Nature: surfaces, what grows on them and their light (material_graph/nature.glsl)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitNatureSurface(GlslGenerator& g, const Node& n) {
			enum { Bark, SmoothBark, Wood, Cut, Leaf, Petal, Needles, Flesh, Gills, Stone, Layers, Crystal, Ore, Bands, Lichen };
			const std::string s = "n" + std::to_string(n.NodeID) + "_s", size = "max(" + g.In(n, "Size", T::Float) + ", 0.01)", rough = g.In(n, "Roughness", T::Float);
			const auto color = [&](const char* name) { return g.In(n, name, T::Vec3) + ", "; };
			// (what it reads goes as arguments: the compiler sees in this code what a surface depends on)
			const std::string at = "LNX_UV, LNX_UV1, LNX_COLOR, " + color("Color"), end = size + ", " + rough + ");";
			const std::string make = "LnxNature " + s + " = lnx_nature_";
			switch (g.Op(n, "Pattern")) {
				case Bark: g.Line(make + "bark(" + at + color("Inside") + end); break;
				case SmoothBark: g.Line(make + "smooth_bark(" + at + color("Inside") + end); break;
				case Wood: g.Line(make + "wood(" + at + color("Inside") + end); break;
				case Cut: g.Line(make + "cut(" + at + color("Inside") + end); break;
				case Leaf: g.Line(make + "leaf(" + at + color("Second") + end); break;
				case Petal: g.Line(make + "petal(" + at + color("Second") + end); break;
				case Needles: g.Line(make + "needles(" + at + color("Second") + size + ", max(" + g.In(n, "Needles", T::Float) + ", 1.0), " + rough + ");"); break;
				case Flesh: g.Line(make + "flesh(LNX_OBJPOS, " + at + color("Second") + end); break;
				case Bands: g.Line(make + "bands(LNX_OBJPOS, " + at + color("Second") + color("Inside") + end); break;
				case Lichen: g.Line(make + "lichen(LNX_OBJPOS, " + at + color("Second") + color("Inside") + end); break;
				case Gills: g.Line(make + "gills(" + at + color("Inside") + end); break;
				case Crystal: g.Line(make + "crystal(LNX_OBJPOS, lnx_view_dir(), LNX_NORMAL, LNX_UV1, LNX_COLOR, " + color("Color") + color("Second") + end); break;
				case Ore: g.Line(make + "ore(LNX_OBJPOS, LNX_UV1, LNX_COLOR, " + color("Color") + color("Inside") + end); break;
				default: g.Line(make + "stone(LNX_OBJPOS, LNX_UV1, LNX_COLOR, " + color("Color") + color("Inside") + color("Vein") + size + ", " + rough + ", " + (g.Op(n, "Pattern") == Layers ? "true" : "false") + ");"); break;
			}
			g.Decl(n, "Color", T::Vec4, "vec4(max(" + s + ".Color, vec3(0.0)), 1.0)");
			for (const char* name : { "Roughness", "Height", "Alpha", "Marks", "Edge", "Light" }) g.Decl(n, name, T::Float, s + "." + name);
		}

		void EmitNatureScan(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID), folder = g.Prop(n, "Scan");
			const auto scan = Nature::OpenScan(folder, Project::ResolveAssetPath(folder));
			const int color = scan ? g.AddTexture(folder + "/color.jpg", true) : -1, normal = scan ? g.AddTexture(folder + "/normal.jpg") : -1, surface = scan ? g.AddTexture(folder + "/surface.jpg") : -1;
			if (color < 0 || normal < 0 || surface < 0) {   // missing: magenta, like an image
				g.Decl(n, "Color", T::Vec4, "vec4(1.0, 0.0, 1.0, 1.0)");
				g.Decl(n, "Normal", T::Vec3, "LNX_NORMAL");
				for (const char* name : { "Roughness", "Alpha", "Light" }) g.Decl(n, name, T::Float, "1.0");
				for (const char* name : { "Height", "Marks", "Edge" }) g.Decl(n, name, T::Float, "0.0");
				return;
			}
			const std::string c = "u_GraphTex" + std::to_string(color), m = "u_GraphTex" + std::to_string(normal), s = "u_GraphTex" + std::to_string(surface), relief = g.In(n, "Relief", T::Float);
			const bool sides = g.Op(n, "Mapping") == 1;
			const float mean = glm::dot(scan->Mean, glm::vec3(0.2126f, 0.7152f, 0.0722f));
			// (bark and stone tile: they are mixed with moved copies of themselves. The picture of a leaf is one leaf)
			const std::string textures = c + ", " + s + ", " + m, size = "max(" + g.In(n, "Size", T::Float) + ", 0.01)";
			if (sides) {
				g.Line("vec3 " + id + "_o = normalize(transpose(mat3(LNX_MODEL)) * LNX_NORMAL), " + id + "_p = LNX_OBJPOS / " + size + ";");
				g.Line("LnxPhoto " + id + "_m = lnx_nature_photo_sides(" + textures + ", " + id + "_p, " + id + "_o, vec2(" + Lit(1.0f / scan->Meters.x) + ", " + Lit(1.0f / scan->Meters.y) + "), " + Lit(mean) + ", " + relief + ");");
				g.Decl(n, "Normal", T::Vec3, "normalize(mat3(LNX_MODEL) * " + id + "_m.Normal)");
			}
			else if (scan->Skin && !scan->Mask) {
				g.Line("LnxPhoto " + id + "_m = lnx_nature_photo(" + textures + ", LNX_UV, LNX_OBJPOS * (" + Lit(1.0f / scan->Meters.x) + " / " + size + "), " + Lit(mean) + ");");
				g.Decl(n, "Normal", T::Vec3, "lnx_normal_map(vec4(" + id + "_m.Normal, 1.0), " + relief + ")");
			}
			else {
				g.Line("LnxPhoto " + id + "_m = LnxPhoto(LNX_TEXTURE(" + c + ", LNX_UV).rgb, LNX_TEXTURE(" + s + ", LNX_UV).rgb, vec3(0.5, 0.5, 1.0));");
				g.Decl(n, "Normal", T::Vec3, "lnx_normal_map(LNX_TEXTURE(" + m + ", LNX_UV), " + relief + ")");
			}
			g.Line("LnxNature " + id + "_n = lnx_nature_scan(" + id + "_m.Color, " + id + "_m.Surface, LNX_OBJPOS, LNX_UV1, LNX_COLOR, " + g.In(n, "Color", T::Vec3) + ", " + g.In(n, "Second", T::Vec3) + ", " + (sides ? g.In(n, "Vein", T::Vec3) : std::string("vec3(0.0)")) + ", " +
				Lit(mean) + ", " + g.In(n, "Tint", T::Float) + ", " + g.In(n, "Roughness", T::Float) + ", " + Lit(scan->Depth) + ", " + (sides ? "true" : "false") + ", " + (scan->Mask ? "true" : "false") + ");");
			g.Decl(n, "Color", T::Vec4, "vec4(max(" + id + "_n.Color, vec3(0.0)), 1.0)");
			for (const char* name : { "Roughness", "Height", "Alpha", "Marks", "Edge", "Light" }) g.Decl(n, name, T::Float, id + "_n." + name);
		}

		void EmitNatureGrowth(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID) + "_g";
			g.Line("vec4 " + id + " = lnx_nature_growth(LNX_OBJPOS, LNX_NORMAL, " + g.In(n, "Base Height", T::Float) + ", " + g.In(n, "Amount", T::Float) + ", max(" + g.In(n, "Size", T::Float) + ", 0.01));");
			g.Decl(n, "Color", T::Vec4, "vec4(mix(" + g.In(n, "Base", T::Vec3) + ", " + g.In(n, "Color", T::Vec3) + " * " + id + ".y, " + id + ".x), 1.0)");
			g.Decl(n, "Roughness", T::Float, "mix(" + g.In(n, "Base Roughness", T::Float) + ", " + g.In(n, "Roughness", T::Float) + ", " + id + ".x)");
			g.Decl(n, "Height", T::Float, "mix(" + g.In(n, "Base Height", T::Float) + ", " + id + ".z, " + id + ".x * 0.8)");
			g.Decl(n, "Amount", T::Float, id + ".x");
		}

		void EmitNatureGlow(GlslGenerator& g, const Node& n) {
			const int where = g.Op(n, "Where");
			const std::string along = g.Op(n, "Of") == 1 ? "clamp(-LNX_COLOR.z, 0.0, 1.0)" : "clamp(LNX_UV1.y, 0.0, 1.0)";
			const std::string marks = where == 2 ? g.In(n, "Marks", T::Float, "-1.0", T::Float) : "-1.0", edge = where == 4 ? g.In(n, "Edge", T::Float, "1.0", T::Float) : "1.0";
			// (still: the clock is not read, and the path tracer does not take it for something that changes)
			const bool beats = g.PinActive(n, "Pulse", 0.001f, true);
			g.Decl(n, "Color", T::Vec4, "vec4(" + g.In(n, "Color", T::Vec3) + ", 1.0)");
			g.Decl(n, "Strength", T::Float, g.In(n, "Strength", T::Float) + " * lnx_nature_glow(" + std::to_string(where) + ", LNX_OBJPOS, " + along + ", " + marks + ", " + edge + ", LNX_UV1.x, max(" +
				g.In(n, "Size", T::Float) + ", 0.01), " + (beats ? g.In(n, "Pulse", T::Float) + ", u_GraphParams[0].x)" : "0.0, 0.0)"));
		}

	}

	void RegisterNatureNodes(NodeEmitterRegistry& registry) {
		registry.Add({ NatureSurfaceNode }, EmitNatureSurface);
		registry.Add({ NatureScanNode }, EmitNatureScan);
		registry.Add({ NatureGrowthNode }, EmitNatureGrowth);
		registry.Add({ NatureGlowNode }, EmitNatureGlow);
	}

}
