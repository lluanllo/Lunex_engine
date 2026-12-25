#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <string>

// World nodes: the Background the sky is baked from, the world's Environment Texture, the Day Night Sky, and the
// World Volume and Volumetric Clouds (they reach the renderer as values, WorldVolume and WorldClouds; here they are
// empty closures)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		std::string Number(float value) { return std::to_string(value); }

		void EmitBackground(GlslGenerator& g, const Node& n) {
			const std::string b = g.Var(n, "Background");
			g.Line("LnxBSDF " + b + " = lnx_bsdf_default();");
			g.Line(b + ".BaseColor = vec3(0.0); " + b + ".Specular = 0.0; " + b + ".Roughness = 1.0;");
			g.Line(b + ".Emission = " + g.In(n, "Color", T::Vec3) + " * " + g.In(n, "Strength", T::Float) + ";");
			g.RegisterOut(n, "Background", T::BSDF);
		}

		// Same turn as the sky renderer gives an HDRI (about +Y), same equirect layout as the material Environment Texture
		void EmitEnvironmentTexture(GlslGenerator& g, const Node& n) {
			const std::string id = "n" + std::to_string(n.NodeID);
			const std::string path = g.Prop(n, WorldNodes::ImageProperty);
			const std::string tint = g.In(n, "Tint", T::Vec3);
			// HDR files are linear light; other images are sRGB textures (decoded by the GPU)
			const int tex = path.empty() ? -1 : g.AddTexture(path, !stbi_is_hdr(path.c_str()));
			if (tex < 0) {
				g.Decl(n, "Color", T::Vec4, "vec4(" + tint + " * 0.0, 1.0)");
				return;
			}
			const float angle = WorldNodes::GetFloat(n, WorldNodes::RotationProperty) * 0.01745329252f;
			const float blur = std::clamp(WorldNodes::GetFloat(n, WorldNodes::BlurProperty), 0.0f, 1.0f);
			const std::string sampler = "u_GraphTex" + std::to_string(tex);
			g.Line("vec3 " + id + "_d = " + g.In(n, "Vector", T::Vec3, "-lnx_view_dir()") + ";");
			g.Line(id + "_d = vec3(" + Number(std::cos(angle)) + " * " + id + "_d.x - " + Number(std::sin(angle)) + " * " + id + "_d.z, " + id + "_d.y, " +
				Number(std::sin(angle)) + " * " + id + "_d.x + " + Number(std::cos(angle)) + " * " + id + "_d.z);");
			// Explicit level: no derivatives across the seam of the equirect, and Blur walks down the mips
			g.Line("vec4 " + id + "_c = textureLod(" + sampler + ", lnx_env_uv(" + id + "_d, 0), " + Number(blur) + " * float(textureQueryLevels(" + sampler + ") - 1));");
			g.Decl(n, "Color", T::Vec4, "vec4(" + id + "_c.rgb * " + tint + ", 1.0)");
		}

		void EmitDaySky(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Color", T::Vec4, "vec4(lnx_day_sky(-lnx_view_dir(), " + g.In(n, WorldNodes::SunInput, T::Vec4) + ", " + g.In(n, WorldNodes::MoonInput, T::Vec4) +
				", vec3(" + g.In(n, "Air", T::Float) + ", " + g.In(n, "Dust", T::Float) + ", " + g.In(n, "Ozone", T::Float) + "), " +
				g.In(n, "Ground", T::Vec3) + ", " + g.In(n, "Night Light", T::Float) + "), 1.0)");
		}

		// A closure that is not there: `output` is the only pin of the node
		void EmitNothing(GlslGenerator& g, const Node& n, const char* output) {
			const std::string b = g.Var(n, output);
			g.Line("LnxBSDF " + b + " = lnx_bsdf_default();");
			g.Line(b + ".BaseColor = vec3(0.0); " + b + ".Specular = 0.0;");
			g.RegisterOut(n, output, T::BSDF);
		}

	}

	void RegisterWorldNodes(NodeEmitterRegistry& registry) {
		registry.Add({ WorldNodes::Background }, EmitBackground);
		registry.Add({ WorldNodes::EnvironmentTexture }, EmitEnvironmentTexture);
		registry.Add({ WorldNodes::DaySky }, EmitDaySky);
		registry.Add({ WorldNodes::Volume }, [](GlslGenerator& g, const Node& n) { EmitNothing(g, n, "Volume"); });
		registry.Add({ WorldNodes::Clouds }, [](GlslGenerator& g, const Node& n) { EmitNothing(g, n, "Clouds"); });
	}

}
