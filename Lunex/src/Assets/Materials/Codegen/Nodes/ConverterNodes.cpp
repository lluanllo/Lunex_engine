#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <cmath>

// Converter nodes: Math, Map Range, Clamp, Color Ramp, separate / combine, blackbody, wavelength (and the legacy Multiply)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitMath(GlslGenerator& g, const Node& n) {
			const std::string a = g.In(n, "A", T::Float);
			const std::string b = g.Visible(n, "B") ? g.In(n, "B", T::Float) : "0.0";
			const std::string c = g.Visible(n, "C") ? g.In(n, "C", T::Float) : "0.0";
			std::string r = "lnx_math(" + std::to_string(g.Op(n, "Operation")) + ", " + a + ", " + b + ", " + c + ")";
			if (g.Toggle(n, "Clamp")) r = "clamp(" + r + ", 0.0, 1.0)";
			g.Decl(n, "Value", T::Float, r);
		}

		void EmitMapRange(GlslGenerator& g, const Node& n) {
			const int interp = g.Op(n, "Interpolation");
			const std::string steps = interp == 1 ? g.In(n, "Steps", T::Float) : "4.0";
			g.Decl(n, "Result", T::Float, "lnx_map_range(" + g.In(n, "Value", T::Float) + ", " + g.In(n, "From Min", T::Float) + ", " + g.In(n, "From Max", T::Float) + ", " +
				g.In(n, "To Min", T::Float) + ", " + g.In(n, "To Max", T::Float) + ", " + steps + ", " + std::to_string(interp) + ", " +
				(g.Toggle(n, "Clamp") ? "true" : "false") + ")");
		}

		void EmitClamp(GlslGenerator& g, const Node& n) {
			const std::string mn = g.In(n, "Min", T::Float), mx = g.In(n, "Max", T::Float);
			const std::string v = g.In(n, "Value", T::Float);
			g.Decl(n, "Result", T::Float, g.Op(n, "Clamp Type") == 1
				? "clamp(" + v + ", min(" + mn + ", " + mx + "), max(" + mn + ", " + mx + "))"
				: "clamp(" + v + ", " + mn + ", " + mx + ")");
		}

		void EmitColorRamp(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const auto stops = ParseRamp(g.Prop(n, "Stops"));
			const int interp = g.Op(n, "Interpolation");
			g.Line("float " + id + "_t = clamp(" + g.In(n, "Fac", T::Float) + ", 0.0, 1.0);");
			std::vector<int> colorSlots, posSlots;
			for (int i = 0; i < static_cast<int>(stops.size()); i++) {
				ParamRef c{ n.NodeID, 0, i, false }, p{ n.NodeID, 0, i, true };
				colorSlots.push_back(g.AddParam(c));
				posSlots.push_back(g.AddParam(p));
			}
			g.Line("vec4 " + id + "_c = " + g.ParamExpr(colorSlots[0], T::Vec4) + ";");
			for (size_t i = 1; i < stops.size(); i++) {
				const std::string p0 = g.ParamExpr(posSlots[i - 1], T::Float), p1 = g.ParamExpr(posSlots[i], T::Float);
				std::string w;
				if (interp == 2) w = "step(" + p1 + ", " + id + "_t)";
				else {
					w = "clamp((" + id + "_t - " + p0 + ") / max(" + p1 + " - " + p0 + ", 1e-5), 0.0, 1.0)";
					if (interp == 1) w = "smoothstep(0.0, 1.0, " + w + ")";
				}
				g.Line(id + "_c = mix(" + id + "_c, " + g.ParamExpr(colorSlots[i], T::Vec4) + ", " + w + ");");
			}
			g.Decl(n, "Color", T::Vec4, id + "_c");
			g.Decl(n, "Alpha", T::Float, id + "_c.a");
		}

		void EmitSeparateColor(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec4 " + id + "_c = " + g.In(n, "Color", T::Vec4) + ";");
			if (g.Prop(n, "Mode", "RGB") == "HSV") g.Line(id + "_c.rgb = lnx_rgb2hsv(" + id + "_c.rgb);");
			g.Decl(n, "Red", T::Float, id + "_c.r");
			g.Decl(n, "Green", T::Float, id + "_c.g");
			g.Decl(n, "Blue", T::Float, id + "_c.b");
			g.Decl(n, "Alpha", T::Float, id + "_c.a");
		}

		void EmitCombineColor(GlslGenerator& g, const Node& n) {
			std::string rgb = "vec3(" + g.In(n, "Red", T::Float) + ", " + g.In(n, "Green", T::Float) + ", " + g.In(n, "Blue", T::Float) + ")";
			if (g.Prop(n, "Mode", "RGB") == "HSV") rgb = "lnx_hsv2rgb(" + rgb + ")";
			g.Decl(n, "Color", T::Vec4, "vec4(" + rgb + ", 1.0)");
		}

		void EmitSeparateXYZ(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec3 " + id + "_v = " + g.In(n, "Vector", T::Vec3) + ";");
			g.Decl(n, "X", T::Float, id + "_v.x");
			g.Decl(n, "Y", T::Float, id + "_v.y");
			g.Decl(n, "Z", T::Float, id + "_v.z");
		}

		void EmitCombineXYZ(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Vector", T::Vec3, "vec3(" + g.In(n, "X", T::Float) + ", " + g.In(n, "Y", T::Float) + ", " + g.In(n, "Z", T::Float) + ")");
		}

		void EmitRGBToBW(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Val", T::Float, "lnx_luma(" + g.In(n, "Color", T::Vec3) + ")");
		}

		void EmitBlackbody(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Color", T::Vec4, "vec4(lnx_blackbody(" + g.In(n, "Temperature", T::Float) + "), 1.0)"); return;
		}

		void EmitWavelength(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Color", T::Vec4, "vec4(lnx_wavelength(" + g.In(n, "Wavelength", T::Float) + "), 1.0)"); return;
		}

		void EmitFloatCurve(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("float " + id + "_in = " + g.In(n, "Value", T::Float) + ";");
			const std::string v = g.Curve(n, "Curve V", id + "_in");
			g.Decl(n, "Value", T::Float, "mix(" + id + "_in, " + v + ", clamp(" + g.In(n, "Factor", T::Float) + ", 0.0, 1.0))");
		}

		void EmitMultiply(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Result", T::Vec4, g.In(n, "A", T::Vec4) + " * " + g.In(n, "B", T::Vec4));
		}

	}

	void RegisterConverterNodes(NodeEmitterRegistry& registry) {
		registry.Add({ MathNode }, EmitMath);
		registry.Add({ MapRangeNode }, EmitMapRange);
		registry.Add({ ClampNode }, EmitClamp);
		registry.Add({ ColorRampNode }, EmitColorRamp);
		registry.Add({ SeparateColor }, EmitSeparateColor);
		registry.Add({ CombineColor }, EmitCombineColor);
		registry.Add({ SeparateXYZ }, EmitSeparateXYZ);
		registry.Add({ CombineXYZ }, EmitCombineXYZ);
		registry.Add({ RGBToBW }, EmitRGBToBW);
		registry.Add({ BlackbodyNode }, EmitBlackbody);
		registry.Add({ WavelengthNode }, EmitWavelength);
		registry.Add({ FloatCurveNode }, EmitFloatCurve);
		registry.Add({ MultiplyNode }, EmitMultiply);
	}

}
