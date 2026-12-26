#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"
#include "Renderer/Shaders/ShaderSource.h"
#include "Renderer/Style/ShaderFiles.h"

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

		void EmitShaderFile(GlslGenerator& g, const Node& n) {
			const std::string b = g.Var(n, "BSDF");
			g.Line("LnxBSDF " + b + " = lnx_bsdf_default();");
			g.RegisterOut(n, "BSDF", T::BSDF);
			const Ref<ShaderFile> file = ShaderFiles::Get(g.Prop(n, "Path"));
			if (!file) return;
			CompiledGraph& out = g.Output();
			out.ShaderFiles.push_back({ file, file->Version() });
			const auto code = file->Good();
			if (!code || code->Kind != ShaderKind::Surface) return;   // (what is wrong is said in the node)

			const std::string prefix = "my" + std::to_string(n.NodeID) + "_";
			if (out.Functions.find(" " + prefix + "surface(") == std::string::npos) {
				std::vector<std::string> images(ShaderCode::kMaxTextures);
				for (const ShaderValue& v : code->Values)
					if (v.Kind == ShaderValue::Type::Texture) images[v.Slot] = "u_GraphTex" + std::to_string(std::max(g.AddTexture(g.Prop(n, ("Image " + v.Name).c_str()), v.Color), 0));
				out.Functions += ShaderSource::Load("shared/style/surface.glsl") + "\n" + code->SurfaceGlsl(prefix, images) + ShaderSource::Load("shared/style/end.glsl") + "\n";
			}
			for (const ShaderValue& v : code->Values) {
				if (v.Kind == ShaderValue::Type::Texture || !n.FindInput(v.Name)) continue;
				const char* name = v.Name.c_str();
				std::string value;
				switch (v.Kind) {
					case ShaderValue::Type::Float: value = g.In(n, name, T::Float); break;
					case ShaderValue::Type::Int:   value = "int(floor(" + g.In(n, name, T::Float) + " + 0.5))"; break;
					case ShaderValue::Type::Bool:  value = g.In(n, name, T::Float) + " > 0.5"; break;
					case ShaderValue::Type::Vec2:  value = "(" + g.In(n, name, T::Vec3) + ").xy"; break;
					case ShaderValue::Type::Vec3:  value = g.In(n, name, T::Vec3); break;
					default:                       value = g.In(n, name, T::Vec4); break;
				}
				g.Line(prefix + v.Name + " = " + value + ";");
			}
			if (code->Uses("Time")) g.Line("LnxTime = u_GraphParams[0].x;");
			const std::string m = "n" + std::to_string(n.NodeID) + "_m";
			g.Line("LnxMaterial " + m + ";");
			g.Line(m + ".UV = LNX_UV; " + m + ".Position = LNX_POS; " + m + ".LocalPosition = LNX_OBJPOS; " + m + ".View = normalize(LNX_VIEWPOS - LNX_POS);");
			g.Line(m + ".Color = vec3(0.8); " + m + ".Normal = LNX_NORMAL; " + m + ".Emission = vec3(0.0); " + m + ".Metallic = 0.0; " + m + ".Roughness = 0.5; " + m + ".Alpha = 1.0; " + m + ".Occlusion = 1.0;");
			g.Line(prefix + "surface(" + m + ");");
			g.Line(b + ".BaseColor = max(" + m + ".Color, vec3(0.0)); " + b + ".Normal = normalize(" + m + ".Normal); " + b + ".Emission = max(" + m + ".Emission, vec3(0.0));");
			g.Line(b + ".Metallic = clamp(" + m + ".Metallic, 0.0, 1.0); " + b + ".Roughness = clamp(" + m + ".Roughness, 0.0, 1.0); " + b + ".AO = clamp(" + m + ".Occlusion, 0.0, 1.0);");
			g.Line(b + ".Alpha = clamp(" + m + ".Alpha, 0.0, 1.0);");
			(code->Cutout ? g.CutAlpha : g.PartialAlpha) |= code->Uses("Alpha");
			out.Emissive |= code->Uses("Emission");
		}

	}

	void RegisterCustomNodes(NodeEmitterRegistry& registry) {
		registry.Add({ ParallaxNode }, EmitParallax);
		registry.Add({ CustomCodeNode }, EmitCustomCode);
		registry.Add({ ShaderFileNode }, EmitShaderFile);
	}

}
