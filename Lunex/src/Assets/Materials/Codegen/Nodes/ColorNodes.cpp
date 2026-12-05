#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <cmath>

// Color nodes: Mix, Invert, Hue / Saturation, Bright / Contrast, Gamma, curves, light falloff

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitMix(GlslGenerator& g, const Node& n) {
			const std::string type = g.Prop(n, "Data Type", "Color");
			const std::string f = g.In(n, "Factor", T::Float);
			if (type == "Float") {
				std::string r = "mix(" + g.In(n, "A Float", T::Float) + ", " + g.In(n, "B Float", T::Float) + ", clamp(" + f + ", 0.0, 1.0))";
				if (g.Toggle(n, "Clamp Result")) r = "clamp(" + r + ", 0.0, 1.0)";
				g.Decl(n, "Result Float", T::Float, r);
				g.Decl(n, "Result", T::Vec4, "vec4(vec3(" + g.Var(n, "Result Float") + "), 1.0)");
				g.Decl(n, "Result Vector", T::Vec3, "vec3(" + g.Var(n, "Result Float") + ")");
			}
			else if (type == "Vector") {
				g.Decl(n, "Result Vector", T::Vec3, "mix(" + g.In(n, "A Vector", T::Vec3) + ", " + g.In(n, "B Vector", T::Vec3) + ", clamp(" + f + ", 0.0, 1.0))");
				g.Decl(n, "Result", T::Vec4, "vec4(" + g.Var(n, "Result Vector") + ", 1.0)");
				g.Decl(n, "Result Float", T::Float, "lnx_avg(" + g.Var(n, "Result Vector") + ")");
			}
			else {
				g.Decl(n, "Result", T::Vec4, "lnx_blend(" + std::to_string(g.Op(n, "Blending")) + ", " + f + ", " + g.In(n, "A", T::Vec4) + ", " + g.In(n, "B", T::Vec4) + ", " +
					(g.Toggle(n, "Clamp Result") ? "true" : "false") + ")");
				g.Decl(n, "Result Float", T::Float, "lnx_luma(" + g.Var(n, "Result") + ".rgb)");
				g.Decl(n, "Result Vector", T::Vec3, g.Var(n, "Result") + ".rgb");
			}
		}

		void EmitInvert(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const std::string c = g.In(n, "Color", T::Vec4);
			g.Line("vec4 " + id + "_c = " + c + ";");
			g.Decl(n, "Color", T::Vec4, "vec4(mix(" + id + "_c.rgb, 1.0 - " + id + "_c.rgb, " + g.In(n, "Fac", T::Float) + "), " + id + "_c.a)");
		}

		void EmitHueSatVal(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec4 " + id + "_c = " + g.In(n, "Color", T::Vec4) + ";");
			g.Line("vec3 " + id + "_h = lnx_rgb2hsv(" + id + "_c.rgb);");
			g.Line(id + "_h.x = fract(" + id + "_h.x + " + g.In(n, "Hue", T::Float) + " - 0.5);");
			g.Line(id + "_h.y = clamp(" + id + "_h.y * " + g.In(n, "Saturation", T::Float) + ", 0.0, 1.0);");
			g.Line(id + "_h.z *= " + g.In(n, "Value", T::Float) + ";");
			g.Decl(n, "Color", T::Vec4, "vec4(mix(" + id + "_c.rgb, lnx_hsv2rgb(" + id + "_h), " + g.In(n, "Fac", T::Float) + "), " + id + "_c.a)");
		}

		void EmitBrightContrast(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const std::string contrast = g.In(n, "Contrast", T::Float);
			g.Line("vec4 " + id + "_c = " + g.In(n, "Color", T::Vec4) + ";");
			g.Decl(n, "Color", T::Vec4, "vec4(max((1.0 + " + contrast + ") * " + id + "_c.rgb + (" + g.In(n, "Bright", T::Float) + " - " + contrast + " * 0.5), vec3(0.0)), " + id + "_c.a)");
		}

		void EmitGamma(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec4 " + id + "_c = " + g.In(n, "Color", T::Vec4) + ";");
			g.Decl(n, "Color", T::Vec4, "vec4(pow(max(" + id + "_c.rgb, vec3(0.0)), vec3(" + g.In(n, "Gamma", T::Float) + ")), " + id + "_c.a)");
		}

		void EmitLightFalloff(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("float " + id + "_r = length(LNX_POS - LNX_VIEWPOS);");
			g.Line("float " + id + "_s = " + g.In(n, "Strength", T::Float) + ";");
			g.Line("{ float sm = " + g.In(n, "Smooth", T::Float) + "; if (sm > 0.0) " + id + "_s *= (" + id + "_r * " + id + "_r) / (sm + " + id + "_r * " + id + "_r); }");
			g.Decl(n, "Quadratic", T::Float, id + "_s");
			g.Decl(n, "Linear", T::Float, id + "_s * " + id + "_r");
			g.Decl(n, "Constant", T::Float, id + "_s * " + id + "_r * " + id + "_r");
		}

		void EmitRGBCurves(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec4 " + id + "_in = " + g.In(n, "Color", T::Vec4) + ";");
			g.Line("vec3 " + id + "_o = " + id + "_in.rgb;");
			const char* ch[3] = { "Curve R", "Curve G", "Curve B" };
			const char* sw[3] = { "r", "g", "b" };
			for (int i = 0; i < 3; i++) {
				const std::string c = g.Curve(n, "Curve C", id + "_in." + sw[i]);
				g.Line(id + "_o." + sw[i] + " = " + g.Curve(n, ch[i], c) + ";");
			}
			g.Decl(n, "Color", T::Vec4, "vec4(mix(" + id + "_in.rgb, " + id + "_o, clamp(" + g.In(n, "Fac", T::Float) + ", 0.0, 1.0)), " + id + "_in.a)");
		}

	}

	void RegisterColorNodes(NodeEmitterRegistry& registry) {
		registry.Add({ MixNode }, EmitMix);
		registry.Add({ InvertNode }, EmitInvert);
		registry.Add({ HueSatValNode }, EmitHueSatVal);
		registry.Add({ BrightContrast }, EmitBrightContrast);
		registry.Add({ GammaNode }, EmitGamma);
		registry.Add({ LightFalloffNode }, EmitLightFalloff);
		registry.Add({ RGBCurvesNode }, EmitRGBCurves);
	}

}
