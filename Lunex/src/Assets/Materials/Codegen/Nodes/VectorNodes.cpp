#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <cmath>

// Vector nodes: Mapping, Normal Map, Bump, Vector Math, displacement, rotations and transforms

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitMapping(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Vector", T::Vec3, "lnx_mapping(" + g.In(n, "Vector", T::Vec3, "vec3(LNX_UV, 0.0)") + ", " + g.In(n, "Location", T::Vec3) + ", " +
				g.In(n, "Rotation", T::Vec3) + ", " + g.In(n, "Scale", T::Vec3) + ", " + std::to_string(g.Op(n, "Type")) + ")");
		}

		void EmitNormalMap(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Normal", T::Vec3, "lnx_normal_map(" + g.In(n, "Color", T::Vec4) + ", " + g.In(n, "Strength", T::Float) + ")");
		}

		void EmitBump(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Normal", T::Vec3, "lnx_bump(" + g.In(n, "Strength", T::Float) + ", " + g.In(n, "Distance", T::Float) + ", " + g.In(n, "Height", T::Float) + ", " +
				"normalize(" + g.In(n, "Normal", T::Vec3, "LNX_NORMAL") + "), " + (g.Toggle(n, "Invert") ? "true" : "false") + ")");
		}

		void EmitVectorMath(GlslGenerator& g, const Node& n) {
			const int op = g.Op(n, "Operation");
			const std::string a = g.In(n, "A", T::Vec3);
			const std::string b = g.Visible(n, "B") ? g.In(n, "B", T::Vec3) : "vec3(0.0)";
			const std::string c = g.Visible(n, "C") ? g.In(n, "C", T::Vec3) : "vec3(0.0)";
			const std::string s = g.Visible(n, "Scale") ? g.In(n, "Scale", T::Float) : "1.0";
			g.Decl(n, "Vector", T::Vec3, "lnx_vmath(" + std::to_string(op) + ", " + a + ", " + b + ", " + c + ", " + s + ")");
			g.Decl(n, "Value", T::Float, "lnx_vmath_value(" + std::to_string(op) + ", " + a + ", " + b + ")");
		}

		void EmitDisplacement(GlslGenerator& g, const Node& n) {
			std::string N = g.In(n, "Normal", T::Vec3, "LNX_NORMAL");
			g.Decl(n, "Displacement", T::Vec3, "(" + g.In(n, "Height", T::Float) + " - " + g.In(n, "Midlevel", T::Float) + ") * " + g.In(n, "Scale", T::Float) + " * normalize(" + N + ")");
		}

		void EmitVectorDisplacement(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec3 " + id + "_v = (" + g.In(n, "Vector", T::Vec3) + " - vec3(" + g.In(n, "Midlevel", T::Float) + ")) * " + g.In(n, "Scale", T::Float) + ";");
			const int space = g.Op(n, "Space");
			if (space == 0) g.Decl(n, "Displacement", T::Vec3, "LNX_TBN * " + id + "_v");
			else if (space == 1) g.Decl(n, "Displacement", T::Vec3, "mat3(LNX_MODEL) * " + id + "_v");
			else g.Decl(n, "Displacement", T::Vec3, id + "_v");
		}

		void EmitNormal(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const int slot = g.AddParam({ n.NodeID, 0 });
			g.Line("vec3 " + id + "_dir = normalize(" + g.ParamExpr(slot, T::Vec3) + " + vec3(0.0, 0.0, 1e-6));");
			g.Decl(n, "Normal", T::Vec3, id + "_dir");
			g.Decl(n, "Dot", T::Float, "dot(" + g.In(n, "Normal", T::Vec3) + ", " + id + "_dir)");
		}

		void EmitVectorCurves(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec3 " + id + "_in = " + g.In(n, "Vector", T::Vec3) + ";");
			const std::string x = g.Curve(n, "Curve X", id + "_in.x");
			const std::string y = g.Curve(n, "Curve Y", id + "_in.y");
			const std::string z = g.Curve(n, "Curve Z", id + "_in.z");
			g.Decl(n, "Vector", T::Vec3, "mix(" + id + "_in, vec3(" + x + ", " + y + ", " + z + "), clamp(" + g.In(n, "Fac", T::Float) + ", 0.0, 1.0))");
		}

		void EmitVectorRotate(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const int type = g.Op(n, "Type");
			const bool inv = g.Prop(n, "Invert", "0") == "1";
			g.Line("vec3 " + id + "_c = " + g.In(n, "Center", T::Vec3) + ";");
			g.Line("vec3 " + id + "_v = " + g.In(n, "Vector", T::Vec3) + " - " + id + "_c;");
			std::string r;
			if (type == 4) {
				g.Line("mat3 " + id + "_m = lnx_euler(" + g.In(n, "Rotation", T::Vec3) + ");");
				r = (inv ? "transpose(" + id + "_m)" : id + "_m") + " * " + id + "_v";
			}
			else {
				const std::string axis = type == 0 ? g.In(n, "Axis", T::Vec3) : type == 1 ? "vec3(1.0, 0.0, 0.0)" : type == 2 ? "vec3(0.0, 1.0, 0.0)" : "vec3(0.0, 0.0, 1.0)";
				r = "lnx_rotate_axis(" + id + "_v, " + axis + ", " + std::string(inv ? "-" : "") + g.In(n, "Angle", T::Float) + ")";
			}
			g.Decl(n, "Vector", T::Vec3, r + " + " + id + "_c");
		}

		void EmitVectorTransform(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const int type = g.Op(n, "Type"), from = g.Op(n, "Convert From"), to = g.Op(n, "Convert To");
			g.Line("vec3 " + id + "_v = " + g.In(n, "Vector", T::Vec3) + ";");
			const std::string w = type == 0 ? "1.0" : "0.0";
			// to world
			if (from == 1) g.Line(id + "_v = " + std::string(type == 2 ? "normalize(mat3(transpose(LNX_MODEL_INV)) * " + id + "_v)" : "(LNX_MODEL * vec4(" + id + "_v, " + w + ")).xyz") + ";");
			else if (from == 2) g.Line(id + "_v = (inverse(LNX_VIEW) * vec4(" + id + "_v, " + w + ")).xyz;");
			// world to target
			if (to == 1) g.Line(id + "_v = " + std::string(type == 2 ? "normalize(mat3(transpose(LNX_MODEL)) * " + id + "_v)" : "(LNX_MODEL_INV * vec4(" + id + "_v, " + w + ")).xyz") + ";");
			else if (to == 2) g.Line(id + "_v = (LNX_VIEW * vec4(" + id + "_v, " + w + ")).xyz;");
			g.Decl(n, "Vector", T::Vec3, id + "_v");
		}

	}

	void RegisterVectorNodes(NodeEmitterRegistry& registry) {
		registry.Add({ MappingNode }, EmitMapping);
		registry.Add({ NormalMapNode }, EmitNormalMap);
		registry.Add({ BumpNode }, EmitBump);
		registry.Add({ VectorMathNode }, EmitVectorMath);
		registry.Add({ DisplacementNode }, EmitDisplacement);
		registry.Add({ VectorDisplacementNode }, EmitVectorDisplacement);
		registry.Add({ NormalNode }, EmitNormal);
		registry.Add({ VectorCurvesNode }, EmitVectorCurves);
		registry.Add({ VectorRotateNode }, EmitVectorRotate);
		registry.Add({ VectorTransformNode }, EmitVectorTransform);
	}

}
