#include "stpch.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/MaterialGraph.h"

// Nature: surfaces, what grows on them and their light (material_graph/nature.glsl)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitNatureSurface(GlslGenerator& g, const Node& n) {
			enum { Bark, SmoothBark, Wood, Cut, Leaf, Petal, Needles, Flesh, Gills, Stone, Layers, Crystal, Ore };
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
				case Gills: g.Line(make + "gills(" + at + color("Inside") + end); break;
				case Crystal: g.Line(make + "crystal(LNX_OBJPOS, lnx_view_dir(), LNX_NORMAL, LNX_UV1, LNX_COLOR, " + color("Color") + color("Second") + end); break;
				case Ore: g.Line(make + "ore(LNX_OBJPOS, LNX_UV1, LNX_COLOR, " + color("Color") + color("Inside") + end); break;
				default: g.Line(make + "stone(LNX_OBJPOS, LNX_UV1, LNX_COLOR, " + color("Color") + color("Inside") + color("Vein") + size + ", " + rough + ", " + (g.Op(n, "Pattern") == Layers ? "true" : "false") + ");"); break;
			}
			g.Decl(n, "Color", T::Vec4, "vec4(max(" + s + ".Color, vec3(0.0)), 1.0)");
			for (const char* name : { "Roughness", "Height", "Alpha", "Marks", "Edge", "Light" }) g.Decl(n, name, T::Float, s + "." + name);
		}

		void EmitNatureGrowth(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID) + "_g";
			g.Line("vec4 " + id + " = lnx_nature_growth(LNX_OBJPOS, LNX_NORMAL, 0.5, " + g.In(n, "Amount", T::Float) + ", max(" + g.In(n, "Size", T::Float) + ", 0.01));");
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
		registry.Add({ NatureGrowthNode }, EmitNatureGrowth);
		registry.Add({ NatureGlowNode }, EmitNatureGlow);
	}

}
