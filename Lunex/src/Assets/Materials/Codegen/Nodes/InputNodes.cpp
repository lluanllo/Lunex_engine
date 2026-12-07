#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"

#include <cmath>

// Input nodes: values, colours and what the renderer knows of the surface (coordinates, geometry, camera, light path...)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		std::string Lower(std::string s) {
			for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return s;
		}

		// A UV set by name: the second one (glTF TEXCOORD_1, Blender "UVMap.001"), else the first
		bool IsSecondUV(const std::string& lower) {
			return lower == "uv1" || lower == "1" || lower == "uvmap.001" || lower == "uvmap1" || lower == "texcoord_1" || lower == "texcoord1";
		}

		void EmitValue(GlslGenerator& g, const Node& n) {
			const int slot = g.AddParam({ n.NodeID, 0 });
			g.RegisterName(n, slot);
			g.Decl(n, "Value", T::Float, g.ParamExpr(slot, T::Float));
		}

		void EmitRGB(GlslGenerator& g, const Node& n) {
			const int slot = g.AddParam({ n.NodeID, 0 });
			g.RegisterName(n, slot);
			g.Decl(n, "Color", T::Vec4, g.ParamExpr(slot, T::Vec4));
		}

		void EmitFresnel(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Fac", T::Float, "lnx_fresnel(" + g.In(n, "IOR", T::Float) + ", " + g.In(n, "Normal", T::Vec3, "LNX_NORMAL") + ")");
		}

		void EmitLayerWeight(GlslGenerator& g, const Node& n) {
			const std::string blend = g.In(n, "Blend", T::Float), N = g.In(n, "Normal", T::Vec3, "LNX_NORMAL");
			g.Decl(n, "Fresnel", T::Float, "lnx_fresnel(1.0 / max(1.0 - clamp(" + blend + ", 0.0, 1.0), 1e-5), " + N + ")");
			g.Decl(n, "Facing", T::Float, "lnx_facing(" + blend + ", " + N + ")");
		}

		void EmitTime(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Seconds", T::Float, "u_GraphParams[0].x");
		}

		void EmitTexCoord(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Decl(n, "Generated", T::Vec3, "LNX_OBJPOS");
			g.Decl(n, "Normal", T::Vec3, "normalize(transpose(mat3(LNX_MODEL)) * LNX_NORMAL)");
			g.Decl(n, "UV", T::Vec3, "vec3(LNX_UV, 0.0)");
			g.Decl(n, "Object", T::Vec3, "LNX_OBJPOS");
			g.Decl(n, "Camera", T::Vec3, "(LNX_VIEW * vec4(LNX_POS, 1.0)).xyz");
			g.Line("vec4 " + id + "_clip = LNX_VIEWPROJ * vec4(LNX_POS, 1.0);");
			g.Decl(n, "Window", T::Vec3, "vec3(" + id + "_clip.xy / max(" + id + "_clip.w, 1e-6) * 0.5 + 0.5, 0.0)");
			g.Decl(n, "Reflection", T::Vec3, "reflect(-lnx_view_dir(), LNX_NORMAL)");
		}

		void EmitGeometry(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Decl(n, "Position", T::Vec3, "LNX_POS");
			g.Decl(n, "Normal", T::Vec3, "LNX_NORMAL");
			g.Decl(n, "Tangent", T::Vec3, "normalize(LNX_TBN[0])");
			g.Line("vec3 " + id + "_tn = normalize(cross(dFdx(LNX_POS), dFdy(LNX_POS)));");
			g.Decl(n, "True Normal", T::Vec3, "(dot(" + id + "_tn, LNX_NORMAL) < 0.0 ? -" + id + "_tn : " + id + "_tn)");
			g.Decl(n, "Incoming", T::Vec3, "lnx_view_dir()");
			g.Decl(n, "Parametric", T::Vec3, "vec3(fract(LNX_UV), 0.0)");
			g.Decl(n, "Backfacing", T::Float, "(gl_FrontFacing ? 0.0 : 1.0)");
			g.Decl(n, "Pointiness", T::Float, "0.5");
			g.Decl(n, "Random Per Island", T::Float, "0.0");
		}

		void EmitAmbientOcclusion(GlslGenerator& g, const Node& n) {
			g.Decl(n, "AO", T::Float, "lnx_ao(normalize(" + g.In(n, "Normal", T::Vec3, "LNX_NORMAL") + "), " + g.In(n, "Distance", T::Float) + ", " +
				(g.Prop(n, "Inside") == "1" ? "true" : "false") + ", " + (g.Prop(n, "Only Local") == "1" ? "true" : "false") + ")");
			g.Decl(n, "Color", T::Vec4, "vec4(" + g.In(n, "Color", T::Vec4) + ".rgb * " + g.Var(n, "AO") + ", 1.0)");
		}

		void EmitAttribute(GlslGenerator& g, const Node& n) {
			const std::string name = Lower(g.Prop(n, "Name"));
			if (name == "col" || name == "color" || name == "color_0" || name == "colour") {   // vertex color
				g.Decl(n, "Color", T::Vec4, "LNX_COLOR");
				g.Decl(n, "Vector", T::Vec3, "LNX_COLOR.rgb");
				g.Decl(n, "Fac", T::Float, "lnx_avg(LNX_COLOR.rgb)");
				g.Decl(n, "Alpha", T::Float, "LNX_COLOR.a");
				return;
			}
			std::string v = "vec3(0.0)";
			if (IsSecondUV(name)) v = "vec3(LNX_UV1, 0.0)";
			else if (name == "uvmap" || name == "uv" || name == "uv0" || name == "texcoord" || name == "texcoord_0") v = "vec3(LNX_UV, 0.0)";
			else if (name == "position" || name == "p") v = "LNX_POS";
			else if (name == "normal" || name == "n") v = "LNX_NORMAL";
			g.Decl(n, "Vector", T::Vec3, v);
			g.Decl(n, "Color", T::Vec4, "vec4(" + g.Var(n, "Vector") + ", 1.0)");
			g.Decl(n, "Fac", T::Float, "lnx_avg(" + g.Var(n, "Vector") + ")");
			g.Decl(n, "Alpha", T::Float, "1.0");
		}

		void EmitBevel(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Normal", T::Vec3, "lnx_bevel(normalize(" + g.In(n, "Normal", T::Vec3, "LNX_NORMAL") + "), " + g.In(n, "Radius", T::Float) + ", " +
				std::to_string(std::clamp(std::atoi(g.Prop(n, "Samples").c_str()), 2, 32)) + ")");
		}

		void EmitCameraData(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec3 " + id + "_v = (LNX_VIEW * vec4(LNX_POS, 1.0)).xyz;");
			g.Decl(n, "View Vector", T::Vec3, "normalize(" + id + "_v)");
			g.Decl(n, "View Z Depth", T::Float, "-" + id + "_v.z");
			g.Decl(n, "View Distance", T::Float, "length(" + id + "_v)");
			g.Decl(n, "Camera Position", T::Vec3, "LNX_CAMERAPOS");
			g.Decl(n, "Camera Forward", T::Vec3, "normalize(-vec3(LNX_VIEW[0][2], LNX_VIEW[1][2], LNX_VIEW[2][2]))");
		}

		void EmitScreenPosition(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec4 " + id + "_clip = LNX_VIEWPROJ * vec4(LNX_POS, 1.0);");
			g.Line("vec2 " + id + "_ndc = " + id + "_clip.xy / max(abs(" + id + "_clip.w), 1e-6);");
			g.Decl(n, "Screen UV", T::Vec3, "vec3(" + id + "_ndc * 0.5 + 0.5, 0.0)");
			g.Decl(n, "Pixel", T::Vec3, "vec3(gl_FragCoord.xy, 0.0)");
			g.Decl(n, "Centered", T::Vec3, "vec3(" + id + "_ndc, 0.0)");
			g.Decl(n, "Depth", T::Float, "-(LNX_VIEW * vec4(LNX_POS, 1.0)).z");
		}

		// The mesh has one vertex color layer (white where it has none)
		void EmitColorAttribute(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Color", T::Vec4, "LNX_COLOR");
			g.Decl(n, "Alpha", T::Float, "LNX_COLOR.a");
		}

		void EmitLightPath(GlslGenerator& g, const Node& n) {
			for (const auto& o : n.Outputs) {
				const int index = static_cast<int>(&o - n.Outputs.data());
				g.Decl(n, o.Name, T::Float, "lnx_light_path(" + std::to_string(index) + ")");
			}
		}

		void EmitObjectInfo(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Location", T::Vec3, "LNX_MODEL[3].xyz");
			g.Decl(n, "Color", T::Vec4, "vec4(1.0)");
			g.Decl(n, "Alpha", T::Float, "1.0");
			g.Decl(n, "Object Index", T::Float, "LNX_OBJECT_ID");
			g.Decl(n, "Material Index", T::Float, "0.0");
			g.Decl(n, "Random", T::Float, "lnx_hash14(vec4(LNX_OBJECT_ID, LNX_MODEL[3].xyz))");
			g.Decl(n, "Scale", T::Vec3, "vec3(length(LNX_MODEL[0].xyz), length(LNX_MODEL[1].xyz), length(LNX_MODEL[2].xyz))");
		}

		void EmitCurvesInfo(GlslGenerator& g, const Node& n) {
			for (const auto& o : n.Outputs) g.Decl(n, o.Name, TypeOf(o.Type), Conv("0.0", T::Float, TypeOf(o.Type)));
		}

		void EmitTangent(GlslGenerator& g, const Node& n) {
			if (g.Prop(n, "Direction Type", "UV Map") == "UV Map") g.Decl(n, "Tangent", T::Vec3, "normalize(LNX_TBN[0])");
			else {
				const int axis = g.Op(n, "Axis");
				const std::string a = axis == 0 ? "vec3(1.0, 0.0, 0.0)" : axis == 1 ? "vec3(0.0, 1.0, 0.0)" : "vec3(0.0, 0.0, 1.0)";
				g.Decl(n, "Tangent", T::Vec3, "normalize(cross(mat3(LNX_MODEL) * " + a + ", LNX_POS - LNX_MODEL[3].xyz) + vec3(1e-6))");
			}
		}

		void EmitUVMap(GlslGenerator& g, const Node& n) {
			g.Decl(n, "UV", T::Vec3, IsSecondUV(Lower(g.Prop(n, "UV Map"))) ? "vec3(LNX_UV1, 0.0)" : "vec3(LNX_UV, 0.0)");
		}

		void EmitWireframe(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Fac", T::Float, "lnx_wireframe(" + g.In(n, "Size", T::Float) + ", " + (g.Prop(n, "Pixel Size") == "1" ? "true" : "false") + ")"); return;
		}

		// Nothing to draw: AOVs are a render pass of Blender
		void EmitAOVOutput(GlslGenerator& g, const Node& n) {
			(void)g; (void)n;
		}

	}

	void RegisterInputNodes(NodeEmitterRegistry& registry) {
		registry.Add({ ValueNode, FloatNode }, EmitValue);
		registry.Add({ RGBNode, ColorNode, WorldNodes::RGB }, EmitRGB);
		registry.Add({ FresnelNode }, EmitFresnel);
		registry.Add({ LayerWeight }, EmitLayerWeight);
		registry.Add({ TimeNode }, EmitTime);
		registry.Add({ TexCoordNode }, EmitTexCoord);
		registry.Add({ GeometryNode }, EmitGeometry);
		registry.Add({ AmbientOcclusionNode }, EmitAmbientOcclusion);
		registry.Add({ AttributeNode }, EmitAttribute);
		registry.Add({ BevelNode }, EmitBevel);
		registry.Add({ CameraDataNode }, EmitCameraData);
		registry.Add({ ScreenPositionNode }, EmitScreenPosition);
		registry.Add({ ColorAttributeNode }, EmitColorAttribute);
		registry.Add({ LightPathNode }, EmitLightPath);
		registry.Add({ ObjectInfoNode }, EmitObjectInfo);
		registry.Add({ CurvesInfoNode, ParticleInfoNode, PointInfoNode, VolumeInfoNode }, EmitCurvesInfo);
		registry.Add({ TangentNode }, EmitTangent);
		registry.Add({ UVMapNode }, EmitUVMap);
		registry.Add({ WireframeNode }, EmitWireframe);
		registry.Add({ AOVOutput }, EmitAOVOutput);
	}

}
