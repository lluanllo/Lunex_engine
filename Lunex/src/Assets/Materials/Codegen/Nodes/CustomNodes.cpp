#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <cmath>

// Nodes with their own code generation beyond the data driven table: Parallax Occlusion and Custom Code

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitParallax(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const std::string path = g.Prop(n, "Path");
			const std::string uv = g.In(n, "Vector", T::Vec3, "vec3(LNX_UV, 0.0)");
			const int tex = path.empty() ? -1 : g.AddTexture(path);
			const std::string v = id + "_pom";
			if (tex >= 0) g.Line("vec3 " + v + " = lnx_parallax(u_GraphTex" + std::to_string(tex) + ", (" + uv + ").xy, " + g.In(n, "Scale", T::Float) + ", " + g.In(n, "Steps", T::Float) + ");");
			else g.Line("vec3 " + v + " = vec3((" + uv + ").xy, 1.0);");
			g.Decl(n, "UV", T::Vec3, "vec3(" + v + ".xy, 0.0)");
			g.Decl(n, "Height", T::Float, v + ".z");
		}

		void EmitCustomCode(GlslGenerator& g, const Node& n) {
			const std::string fn = "lnx_custom_" + std::to_string(n.NodeID);
			if (g.Output().Functions.find(fn + "(") == std::string::npos)
				g.Output().Functions += "vec4 " + fn + "(vec4 A, vec4 B, vec4 C, vec4 D, float time, vec2 uv, vec3 pos, vec3 normal, vec3 view) {\n" + g.Prop(n, "Code", "return vec4(0.0);") + "\n}\n";
			const std::string a = g.In(n, "A", T::Vec4), b = g.In(n, "B", T::Vec4), c = g.In(n, "C", T::Vec4), d = g.In(n, "D", T::Vec4);
			g.Decl(n, "Color", T::Vec4, fn + "(" + a + ", " + b + ", " + c + ", " + d + ", u_GraphParams[0].x, LNX_UV, LNX_POS, LNX_NORMAL, normalize(LNX_VIEWPOS - LNX_POS))");
			g.Decl(n, "Value", T::Float, g.Var(n, "Color") + ".x");
		}

	}

	void RegisterCustomNodes(NodeEmitterRegistry& registry) {
		registry.Add({ ParallaxNode }, EmitParallax);
		registry.Add({ CustomCodeNode }, EmitCustomCode);
	}

}
