#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <cmath>

// Texture nodes: image textures and the procedural ones (noise, Voronoi, wave, brick, sky...)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		void EmitImageTexture(GlslGenerator& g, const Node& n) {
			const std::string& t = n.TypeName;
			const std::string id = "n" + std::to_string(n.NodeID);
			const bool legacy = t == TextureNode;
			const std::string uv = legacy ? std::string("vec3(LNX_UV, 0.0)") : g.In(n, "Vector", T::Vec3, "vec3(LNX_UV, 0.0)");
			const std::string path = g.Prop(n, "Path");
			std::string sample = "vec4(1.0, 0.0, 1.0, 1.0)";   // missing texture: magenta (like Blender)
			if (!path.empty()) {
				std::string space = legacy ? std::string("Non-Color") : g.Prop(n, "Color Space");
				if (space.empty()) space = GuessColorSpace(path);
				// sRGB images are sRGB textures: the GPU decodes before filtering (and the mips are
				// averaged in linear light), so the shader takes them as linear
				const bool color = space == "sRGB";
				const int tex = g.AddTexture(path, color);
				if (tex >= 0) {
					const std::string s = "u_GraphTex" + std::to_string(tex);
					if (legacy) {
						sample = "LNX_TEXTURE(" + s + ", (" + uv + ").xy)";
					}
					else {
						const int cs = color ? 1 : space == "Linear Rec.709" ? 1 : 2;
						sample = "lnx_image_post(lnx_image(" + s + ", " + uv + ", " + std::to_string(g.Op(n, "Projection")) + ", " + Lit(n.Value.x) + ", " +
							std::to_string(g.Op(n, "Extension")) + ", " + std::to_string(g.Op(n, "Interpolation")) + "), " +
							std::to_string(cs) + ", " + std::to_string(g.Op(n, "Alpha")) + ")";
					}
				}
			}
			g.Line("vec4 " + id + "_s = " + sample + ";");
			if (legacy) {
				g.Decl(n, "RGB", T::Vec4, id + "_s");
				g.Decl(n, "R", T::Float, id + "_s.r");
				g.Decl(n, "G", T::Float, id + "_s.g");
				g.Decl(n, "B", T::Float, id + "_s.b");
				g.Decl(n, "A", T::Float, id + "_s.a");
			}
			else {
				g.Decl(n, "Color", T::Vec4, id + "_s");
				g.Decl(n, "Alpha", T::Float, id + "_s.a");
			}
		}

		void EmitCheckerTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("float " + id + "_f;");
			g.Line("vec4 " + id + "_c = lnx_checker(" + g.In(n, "Vector", T::Vec3, "LNX_POS") + ", " + g.In(n, "Color1", T::Vec4) + ", " + g.In(n, "Color2", T::Vec4) + ", " +
				g.In(n, "Scale", T::Float) + ", " + id + "_f);");
			g.Decl(n, "Color", T::Vec4, id + "_c");
			g.Decl(n, "Fac", T::Float, id + "_f");
		}

		void EmitNoiseTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const int dims = std::max(1, g.Op(n, "Dimensions") + 1);
			const int type = g.Op(n, "Type");
			const std::string v = g.Visible(n, "Vector") ? g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") : "vec3(0.0)";
			const std::string w = g.Visible(n, "W") ? g.In(n, "W", T::Float) : "0.0";
			const std::string offset = g.Visible(n, "Offset") ? g.In(n, "Offset", T::Float) : "0.0";
			const std::string gain = g.Visible(n, "Gain") ? g.In(n, "Gain", T::Float) : "1.0";
			g.Line("vec4 " + id + "_n = lnx_noise4(" + v + ", " + w + ", " + std::to_string(dims) + ", " + g.In(n, "Scale", T::Float) + ", " +
				g.In(n, "Detail", T::Float) + ", " + g.In(n, "Roughness", T::Float) + ", " + g.In(n, "Lacunarity", T::Float) + ", " + offset + ", " + gain + ", " +
				g.In(n, "Distortion", T::Float) + ", " + std::to_string(type) + ", " + (g.Prop(n, "Normalize", "1") == "1" ? "true" : "false") + ");");
			g.Decl(n, "Fac", T::Float, id + "_n.w");
			g.Decl(n, "Color", T::Vec4, "vec4(" + id + "_n.rgb, 1.0)");
		}

		void EmitVoronoiTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const int dims = std::max(1, g.Op(n, "Dimensions") + 1);
			const std::string v = g.Visible(n, "Vector") ? g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") : "vec3(0.0)";
			const std::string w = g.Visible(n, "W") ? g.In(n, "W", T::Float) : "0.0";
			g.Line("float " + id + "_d; vec3 " + id + "_c; vec3 " + id + "_p; float " + id + "_w; float " + id + "_r;");
			g.Line("lnx_voronoi4(" + v + ", " + w + ", " + std::to_string(dims) + ", " + g.In(n, "Scale", T::Float) + ", " + g.In(n, "Detail", T::Float) + ", " +
				g.In(n, "Roughness", T::Float) + ", " + g.In(n, "Lacunarity", T::Float) + ", " + g.In(n, "Smoothness", T::Float) + ", " + g.In(n, "Exponent", T::Float) + ", " +
				g.In(n, "Randomness", T::Float) + ", " + std::to_string(g.Op(n, "Feature")) + ", " + std::to_string(g.Op(n, "Distance")) + ", " +
				(g.Prop(n, "Normalize", "0") == "1" ? "true" : "false") + ", " + id + "_d, " + id + "_c, " + id + "_p, " + id + "_w, " + id + "_r);");
			g.Decl(n, "Distance", T::Float, id + "_d");
			g.Decl(n, "Color", T::Vec4, "vec4(" + id + "_c, 1.0)");
			g.Decl(n, "Position", T::Vec3, id + "_p");
			g.Decl(n, "W", T::Float, id + "_w");
			g.Decl(n, "Radius", T::Float, id + "_r");
		}

		void EmitWaveTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("float " + id + "_w = lnx_wave4(" + g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") + ", " + g.In(n, "Scale", T::Float) + ", " + g.In(n, "Distortion", T::Float) + ", " +
				g.In(n, "Detail", T::Float) + ", " + g.In(n, "Detail Scale", T::Float) + ", " + g.In(n, "Detail Roughness", T::Float) + ", " + g.In(n, "Phase Offset", T::Float) + ", " +
				std::to_string(g.Op(n, "Type")) + ", " + std::to_string(g.Op(n, "Direction")) + ", " + std::to_string(g.Op(n, "Profile")) + ");");
			g.Decl(n, "Color", T::Vec4, "vec4(vec3(" + id + "_w), 1.0)");
			g.Decl(n, "Fac", T::Float, id + "_w");
		}

		void EmitGradientTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("float " + id + "_g = lnx_gradient4(" + g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") + ", " + std::to_string(g.Op(n, "Type")) + ");");
			g.Decl(n, "Color", T::Vec4, "vec4(vec3(" + id + "_g), 1.0)");
			g.Decl(n, "Fac", T::Float, id + "_g");
		}

		void EmitBrickTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			auto num = [&](const char* key, const char* fallback) { return Lit(static_cast<float>(std::atof(g.Prop(n, key, fallback).c_str()))); };
			auto inum = [&](const char* key, const char* fallback) { return std::to_string(std::max(0, std::atoi(g.Prop(n, key, fallback).c_str()))); };
			g.Line("vec2 " + id + "_b = lnx_brick(" + g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") + " * " + g.In(n, "Scale", T::Float) + ", " + g.In(n, "Mortar Size", T::Float) + ", " +
				g.In(n, "Mortar Smooth", T::Float) + ", " + g.In(n, "Bias", T::Float) + ", " + g.In(n, "Brick Width", T::Float) + ", " + g.In(n, "Row Height", T::Float) + ", " +
				num("Offset", "0.5") + ", " + inum("Offset Frequency", "2") + ", " + num("Squash", "1.0") + ", " + inum("Squash Frequency", "2") + ");");
			g.Line("vec4 " + id + "_c1 = " + g.In(n, "Color1", T::Vec4) + ";");
			g.Line("if (" + id + "_b.y != 1.0) " + id + "_c1 = mix(" + id + "_c1, " + g.In(n, "Color2", T::Vec4) + ", " + id + "_b.x);");
			g.Decl(n, "Color", T::Vec4, "mix(" + id + "_c1, " + g.In(n, "Mortar", T::Vec4) + ", " + id + "_b.y)");
			g.Decl(n, "Fac", T::Float, id + "_b.y");
		}

		void EmitEnvironmentTexture(GlslGenerator& g, const Node& n) {
			const std::string path = g.Prop(n, "Path");
			const std::string dir = g.In(n, "Vector", T::Vec3, "-lnx_view_dir()");
			std::string sample = "vec4(1.0, 0.0, 1.0, 1.0)";
			if (!path.empty()) {
				std::string space = g.Prop(n, "Color Space");
				if (space.empty()) space = "sRGB";
				const int tex = g.AddTexture(path, space == "sRGB");
				if (tex >= 0) {
					const int cs = space == "Non-Color" ? 2 : 1;   // sRGB: an sRGB texture, already linear
					sample = "lnx_image_post(lnx_image_sample(u_GraphTex" + std::to_string(tex) + ", lnx_env_uv(" + dir + ", " + std::to_string(g.Op(n, "Projection")) + "), 0, " +
						std::to_string(g.Op(n, "Interpolation")) + "), " + std::to_string(cs) + ", 0)";
				}
			}
			g.Decl(n, "Color", T::Vec4, sample);
		}

		void EmitGaborTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const bool is3D = g.Prop(n, "Type", "2D") == "3D";
			const std::string orient = is3D ? g.In(n, "Orientation 3D", T::Vec3)
				: "vec3(cos(" + g.In(n, "Orientation", T::Float) + "), sin(" + g.In(n, "Orientation", T::Float) + "), 0.0)";
			g.Line("vec3 " + id + "_g = lnx_gabor(" + g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") + ", " + g.In(n, "Scale", T::Float) + ", " + g.In(n, "Frequency", T::Float) + ", " +
				g.In(n, "Anisotropy", T::Float) + ", " + orient + ", " + (is3D ? "true" : "false") + ");");
			g.Decl(n, "Value", T::Float, id + "_g.x");
			g.Decl(n, "Phase", T::Float, id + "_g.y");
			g.Decl(n, "Intensity", T::Float, id + "_g.z");
		}

		void EmitIESTexture(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Fac", T::Float, g.In(n, "Strength", T::Float)); return;
		}

		void EmitMagicTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			g.Line("vec4 " + id + "_m = lnx_magic(" + g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") + ", " + g.In(n, "Scale", T::Float) + ", " + g.In(n, "Distortion", T::Float) + ", " +
				std::to_string(std::clamp(std::atoi(g.Prop(n, "Depth", "2").c_str()), 0, 10)) + ");");
			g.Decl(n, "Color", T::Vec4, "vec4(" + id + "_m.rgb, 1.0)");
			g.Decl(n, "Fac", T::Float, id + "_m.w");
		}

		void EmitPointDensityTexture(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Color", T::Vec4, "vec4(0.0, 0.0, 0.0, 1.0)");
			g.Decl(n, "Density", T::Float, "0.0");
		}

		void EmitSkyTexture(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Color", T::Vec4, "vec4(lnx_sky(" + g.In(n, "Vector", T::Vec3, "-lnx_view_dir()") + ", " + g.In(n, "Sun Size", T::Float) + ", " + g.In(n, "Sun Intensity", T::Float) + ", " +
				g.In(n, "Sun Elevation", T::Float) + ", " + g.In(n, "Sun Rotation", T::Float) + ", " + g.In(n, "Air", T::Float) + ", " + g.In(n, "Dust", T::Float) + ", " +
				g.In(n, "Ozone", T::Float) + ", " + (g.Prop(n, "Sun Disc", "1") == "1" ? "true" : "false") + "), 1.0)");
		}

		void EmitWhiteNoiseTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const int dims = g.Op(n, "Dimensions") + 1;
			const std::string v = g.Visible(n, "Vector") ? g.In(n, "Vector", T::Vec3, "LNX_OBJPOS") : "vec3(0.0)";
			const std::string w = g.Visible(n, "W") ? g.In(n, "W", T::Float) : "0.0";
			std::string p;
			if (dims == 1) p = "vec4(" + w + ", 0.0, 0.0, 0.0)";
			else if (dims == 2) p = "vec4((" + v + ").xy, 0.0, 0.0)";
			else if (dims == 3) p = "vec4(" + v + ", 0.0)";
			else p = "vec4(" + v + ", " + w + ")";
			g.Line("vec4 " + id + "_p = " + p + ";");
			g.Decl(n, "Value", T::Float, "lnx_hash14(" + id + "_p)");
			g.Decl(n, "Color", T::Vec4, "vec4(lnx_hash14(" + id + "_p + vec4(1.0, 0.0, 0.0, 0.0)), lnx_hash14(" + id + "_p + vec4(0.0, 2.0, 0.0, 0.0)), lnx_hash14(" + id + "_p + vec4(0.0, 0.0, 3.0, 0.0)), 1.0)");
		}

	}

	void RegisterTextureNodes(NodeEmitterRegistry& registry) {
		registry.Add({ ImageTexture, TextureNode }, EmitImageTexture);
		registry.Add({ CheckerTexture }, EmitCheckerTexture);
		registry.Add({ NoiseTexture }, EmitNoiseTexture);
		registry.Add({ VoronoiTexture }, EmitVoronoiTexture);
		registry.Add({ WaveTexture }, EmitWaveTexture);
		registry.Add({ GradientTexture }, EmitGradientTexture);
		registry.Add({ BrickTexture }, EmitBrickTexture);
		registry.Add({ EnvironmentTexture }, EmitEnvironmentTexture);
		registry.Add({ GaborTexture }, EmitGaborTexture);
		registry.Add({ IESTexture }, EmitIESTexture);
		registry.Add({ MagicTexture }, EmitMagicTexture);
		registry.Add({ PointDensityTexture }, EmitPointDensityTexture);
		registry.Add({ SkyTexture }, EmitSkyTexture);
		registry.Add({ WhiteNoiseTexture }, EmitWhiteNoiseTexture);
	}

}
