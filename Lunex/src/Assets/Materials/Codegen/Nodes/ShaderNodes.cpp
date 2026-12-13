#include "stpch.h"
#include "Assets/Materials/Codegen/NodeEmitterRegistry.h"
#include "Assets/Materials/Codegen/GlslGenerator.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <cmath>

// Shader nodes: closures that fill an LnxBSDF (Principled, Diffuse, Glass, Emission, Mix / Add Shader, volumes...)

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	namespace {

		// Simple closures: start from the default BSDF and set what they define
		std::string Closure(GlslGenerator& g, const Node& n, const char* outName) {
			const std::string b = g.Var(n, outName);
			g.Line("LnxBSDF " + b + " = lnx_bsdf_default();");
			if (n.FindInput("Normal")) g.Line(b + ".Normal = normalize(" + g.In(n, "Normal", T::Vec3, "LNX_NORMAL") + ");");
			g.RegisterOut(n, outName, T::BSDF);
			return b;
		}

		// Anisotropy -1..1: negative values stretch across the tangent
		void Anisotropy(GlslGenerator& g, const Node& n, const std::string& b) {
			const Pin* p = n.FindInput("Anisotropy");
			if (!p || (!g.GetGraph().GetLinkInto(p->PinID) && std::abs(p->DefaultValue.x) < 0.001f)) return;
			const std::string a = "n" + std::to_string(n.NodeID) + "_an";
			g.Line("float " + a + " = clamp(" + g.In(n, "Anisotropy", T::Float) + ", -1.0, 1.0);");
			g.Line(b + ".Anisotropy = abs(" + a + ");");
			g.Line(b + ".Tangent = lnx_aniso_tangent(" + g.In(n, "Tangent", T::Vec3, "LNX_TBN[0]") + ", " + b + ".Normal, " + g.In(n, "Rotation", T::Float) + " + (" + a + " < 0.0 ? 0.25 : 0.0));");
		}

		void EmitPrincipledBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = g.Var(n, "BSDF");
			g.Line("LnxBSDF " + b + " = lnx_bsdf_default();");
			g.Line(b + ".BaseColor = max(" + g.In(n, "Base Color", T::Vec3) + ", vec3(0.0));");
			g.Line(b + ".Metallic = clamp(" + g.In(n, "Metallic", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".IOR = max(" + g.In(n, "IOR", T::Float) + ", 1.0);");
			// Blender 4: F0 from IOR, scaled by "IOR Level" (0.5 = physical)
			g.Line("{ float f0 = (" + b + ".IOR - 1.0) / (" + b + ".IOR + 1.0); f0 *= f0; " + b + ".Specular = clamp(f0 / 0.08 * " + g.In(n, "Specular", T::Float) + " * 2.0, 0.0, 12.5); }");
			g.Line(b + ".SpecularTint = max(" + g.In(n, "Specular Tint", T::Vec3) + ", vec3(0.0));");
			g.Line(b + ".Alpha = clamp(" + g.In(n, "Alpha", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".Normal = normalize(" + g.In(n, "Normal", T::Vec3, "LNX_NORMAL") + ");");
			g.Line(b + ".AO = clamp(" + g.In(n, "Ambient Occlusion", T::Float) + ", 0.0, 1.0);");
			// Subsurface color: the explicit "Subsurface Color" when linked / edited, else the Base Color
			// tinted by the per-channel radius (Blender 4 has no separate SSS color)
			const Pin* sc = n.FindInput("Subsurface Color");
			const bool customSss = sc && (g.GetGraph().GetLinkInto(sc->PinID) || glm::length(sc->DefaultValue - glm::vec4(1.0f, 0.35f, 0.25f, 1.0f)) > 1e-3f);
			std::string sssColor;
			if (customSss) sssColor = g.In(n, "Subsurface Color", T::Vec3);
			else {
				const std::string r = "n" + std::to_string(n.NodeID) + "_rad";
				g.Line("vec3 " + r + " = max(" + g.In(n, "Subsurface Radius", T::Vec3) + ", vec3(0.0));");
				sssColor = b + ".BaseColor * (" + r + " / max(max(" + r + ".x, " + r + ".y), max(" + r + ".z, 1e-4)))";
			}
			g.Line(b + ".Subsurface = vec4(" + sssColor + ", clamp(" + g.In(n, "Subsurface Weight", T::Float) + ", 0.0, 1.0));");
			g.Line(b + ".Transmission = clamp(" + g.In(n, "Transmission Weight", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".Coat = clamp(" + g.In(n, "Coat Weight", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".CoatRoughness = clamp(" + g.In(n, "Coat Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".CoatIOR = max(" + g.In(n, "Coat IOR", T::Float) + ", 1.0);");
			g.Line(b + ".CoatTint = max(" + g.In(n, "Coat Tint", T::Vec3) + ", vec3(0.0));");
			g.Line(b + ".Sheen = clamp(" + g.In(n, "Sheen Weight", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".SheenRoughness = clamp(" + g.In(n, "Sheen Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".SheenTint = max(" + g.In(n, "Sheen Tint", T::Vec3) + ", vec3(0.0));");
			g.Line(b + ".Emission = " + g.In(n, "Emission Color", T::Vec3) + " * " + g.In(n, "Emission Strength", T::Float) + ";");
			if (g.PinActive(n, "Anisotropic", 0.001f, true)) {
				g.Line(b + ".Anisotropy = clamp(" + g.In(n, "Anisotropic", T::Float) + ", 0.0, 1.0);");
				g.Line(b + ".Tangent = lnx_aniso_tangent(" + g.In(n, "Tangent", T::Vec3, "LNX_TBN[0]") + ", " + b + ".Normal, " + g.In(n, "Anisotropic Rotation", T::Float) + ");");
			}
			g.Line(b + ".SubsurfaceRadius = max(" + g.In(n, "Subsurface Radius", T::Vec3) + ", vec3(0.0)) * " + g.In(n, "Subsurface Scale", T::Float) + ";");
			g.Line(b + ".SubsurfaceAlbedo = " + (customSss ? g.In(n, "Subsurface Color", T::Vec3) : b + ".BaseColor") + ";");
			g.Transmission |= g.PinActive(n, "Transmission Weight", 0.001f, true);
			g.PartialAlpha |= g.PinActive(n, "Alpha", 0.999f, false);
			g.RegisterOut(n, "BSDF", T::BSDF);
		}

		void EmitEmissionShader(GlslGenerator& g, const Node& n) {
			const std::string b = g.Var(n, "Emission");
			g.Line("LnxBSDF " + b + " = lnx_bsdf_default();");
			g.Line(b + ".BaseColor = vec3(0.0); " + b + ".Specular = 0.0; " + b + ".Roughness = 1.0;");
			g.Line(b + ".Emission = " + g.In(n, "Color", T::Vec3) + " * " + g.In(n, "Strength", T::Float) + ";");
			g.RegisterOut(n, "Emission", T::BSDF);
		}

		void EmitMixShader(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Shader", T::BSDF, "lnx_bsdf_mix(" + g.In(n, "Shader A", T::BSDF) + ", " + g.In(n, "Shader B", T::BSDF) + ", " + g.In(n, "Fac", T::Float) + ")");
		}

		void EmitAddShader(GlslGenerator& g, const Node& n) {
			g.Decl(n, "Shader", T::BSDF, "lnx_bsdf_add(" + g.In(n, "Shader A", T::BSDF) + ", " + g.In(n, "Shader B", T::BSDF) + ")");
		}

		void EmitDiffuseBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Specular = 0.0; " + b + ".Roughness = 1.0;");
		}

		void EmitGlossyBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Metallic = 1.0; " + b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			Anisotropy(g, n, b);
		}

		void EmitMetallicBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Base Color", T::Vec3) + "; " + b + ".Metallic = 1.0; " + b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".SpecularTint = " + g.In(n, "Edge Tint", T::Vec3) + ";");
			Anisotropy(g, n, b);
		}

		void EmitGlassBSDF(GlslGenerator& g, const Node& n) {
			const std::string& t = n.TypeName;
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".IOR = max(" + g.In(n, "IOR", T::Float) + ", 1.0); " + b + ".Transmission = 1.0; " + b + ".Refract = 1.0;");
			if (t == GlassBSDF) g.Line("{ float f0 = (" + b + ".IOR - 1.0) / (" + b + ".IOR + 1.0); " + b + ".Specular = f0 * f0 / 0.08; }");
			else g.Line(b + ".Specular = 0.0;");
			g.Transmission = true;
		}

		void EmitTransparentBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Specular = 0.0; " + b + ".Roughness = 0.0;");
			g.Line(b + ".Transmission = 1.0; " + b + ".Refract = 0.0; " + b + ".IOR = 1.0;");
			g.Transmission = true;
		}

		void EmitTranslucentBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Specular = 0.0; " + b + ".Roughness = 1.0;");
			g.Line(b + ".Subsurface = vec4(vec3(1.0), 1.0); " + b + ".Translucent = 1.0;");
		}

		void EmitSubsurfaceBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSSRDF");
			const std::string r = "n" + std::to_string(n.NodeID) + "_rad";
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line("vec3 " + r + " = max(" + g.In(n, "Radius", T::Vec3) + ", vec3(0.0));");
			g.Line(b + ".Subsurface = vec4(" + b + ".BaseColor * (" + r + " / max(max(" + r + ".x, " + r + ".y), max(" + r + ".z, 1e-4))), 1.0);");
			g.Line(b + ".SubsurfaceRadius = " + r + " * " + g.In(n, "Scale", T::Float) + "; " + b + ".SubsurfaceAlbedo = " + b + ".BaseColor;");
		}

		void EmitSheenBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = vec3(0.0); " + b + ".Specular = 0.0; " + b + ".Sheen = 1.0;");
			g.Line(b + ".SheenTint = " + g.In(n, "Color", T::Vec3) + "; " + b + ".SheenRoughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
		}

		void EmitToonBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + ";");
			if (g.Op(n, "Component") == 1) g.Line(b + ".Metallic = 1.0; " + b + ".Roughness = clamp(" + g.In(n, "Size", T::Float) + " * 0.5, 0.0, 1.0);");
			else g.Line(b + ".Specular = 0.0; " + b + ".Roughness = 1.0;");
		}

		void EmitHairBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + "; " + b + ".Roughness = clamp((" + g.In(n, "Roughness U", T::Float) + " + " + g.In(n, "Roughness V", T::Float) + ") * 0.35, 0.0, 1.0);");
			// Highlights run across the strands
			g.Line(b + ".Anisotropy = 0.85; " + b + ".Tangent = lnx_aniso_tangent(" + g.In(n, "Tangent", T::Vec3, "LNX_TBN[1]") + ", " + b + ".Normal, 0.25);");
		}

		void EmitPrincipledHair(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + " * " + g.In(n, "Tint", T::Vec3) + "; " + b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".Coat = clamp(" + g.In(n, "Coat", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".Anisotropy = 0.85; " + b + ".Tangent = lnx_aniso_tangent(LNX_TBN[1], " + b + ".Normal, 0.25);");
		}

		void EmitSpecularBSDF(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "BSDF");
			const std::string s = "n" + std::to_string(n.NodeID) + "_spec";
			g.Line(b + ".BaseColor = " + g.In(n, "Base Color", T::Vec3) + "; " + b + ".Roughness = clamp(" + g.In(n, "Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line("vec3 " + s + " = max(" + g.In(n, "Specular", T::Vec3) + ", vec3(0.0));");
			g.Line(b + ".Specular = lnx_luma(" + s + ") / 0.08; " + b + ".SpecularTint = " + s + " / max(lnx_luma(" + s + "), 1e-4);");
			g.Line(b + ".Emission = " + g.In(n, "Emissive Color", T::Vec3) + ";");
			g.Line(b + ".Alpha = 1.0 - clamp(" + g.In(n, "Transparency", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".Coat = clamp(" + g.In(n, "Clear Coat", T::Float) + ", 0.0, 1.0); " + b + ".CoatRoughness = clamp(" + g.In(n, "Clear Coat Roughness", T::Float) + ", 0.0, 1.0);");
			g.Line(b + ".AO = clamp(" + g.In(n, "Ambient Occlusion", T::Float) + ", 0.0, 1.0);");
			g.PartialAlpha |= g.PinActive(n, "Transparency", 0.001f, true);
		}

		void EmitHoldoutShader(GlslGenerator& g, const Node& n) {
			const std::string b = Closure(g, n, "Holdout");
			g.Line(b + ".BaseColor = vec3(0.0); " + b + ".Specular = 0.0; " + b + ".Roughness = 1.0;");
		}

		void EmitPrincipledVolume(GlslGenerator& g, const Node& n) {
			const std::string& t = n.TypeName;
			// No volumetrics in the raster engine: plugged into a surface it shows its color
			const std::string b = Closure(g, n, "Volume");
			g.Line(b + ".BaseColor = " + g.In(n, "Color", T::Vec3) + ";");
			const std::string d = "max(" + g.In(n, "Density", T::Float) + ", 0.0)";
			const std::string c = "clamp(" + b + ".BaseColor, 0.0, 1.0)";
			if (t == VolumeAbsorption) g.Line(b + ".VolAbsorption = (1.0 - " + c + ") * " + d + ";");
			else {
				g.Line(b + ".VolScatter = " + c + " * " + d + "; " + b + ".VolG = clamp(" + g.In(n, "Anisotropy", T::Float) + ", -0.98, 0.98);");
				if (t == PrincipledVolume) {
					g.Line(b + ".VolAbsorption = (1.0 - " + c + ") * (1.0 - sqrt(clamp(" + g.In(n, "Absorption Color", T::Vec3) + ", 0.0, 1.0))) * " + d + ";");
					g.Line(b + ".VolEmission = " + g.In(n, "Emission Color", T::Vec3) + " * " + g.In(n, "Emission Strength", T::Float) + " + vec3(lnx_blackbody(" +
						g.In(n, "Temperature", T::Float) + ")) * " + g.In(n, "Blackbody Tint", T::Vec3) + " * " + g.In(n, "Blackbody Intensity", T::Float) + ";");
				}
			}
		}

		void EmitShaderToRGB(GlslGenerator& g, const Node& n) {
			const std::string c = "n" + std::to_string(n.NodeID) + "_s2r";
			g.Line("vec4 " + c + " = lnx_shader_to_rgb(" + g.In(n, "Shader", T::BSDF) + ");");
			g.Decl(n, "Color", T::Vec4, "vec4(" + c + ".rgb, 1.0)");
			g.Decl(n, "Alpha", T::Float, c + ".a");
			g.ShaderToRGB = true;
		}

	}

	void RegisterShaderNodes(NodeEmitterRegistry& registry) {
		registry.Add({ PrincipledBSDF }, EmitPrincipledBSDF);
		registry.Add({ EmissionShader }, EmitEmissionShader);
		registry.Add({ MixShader }, EmitMixShader);
		registry.Add({ AddShader }, EmitAddShader);
		registry.Add({ DiffuseBSDF }, EmitDiffuseBSDF);
		registry.Add({ GlossyBSDF }, EmitGlossyBSDF);
		registry.Add({ MetallicBSDF }, EmitMetallicBSDF);
		registry.Add({ GlassBSDF, RefractionBSDF }, EmitGlassBSDF);
		registry.Add({ TransparentBSDF, RayPortalBSDF }, EmitTransparentBSDF);
		registry.Add({ TranslucentBSDF }, EmitTranslucentBSDF);
		registry.Add({ SubsurfaceBSDF }, EmitSubsurfaceBSDF);
		registry.Add({ SheenBSDF }, EmitSheenBSDF);
		registry.Add({ ToonBSDF }, EmitToonBSDF);
		registry.Add({ HairBSDF }, EmitHairBSDF);
		registry.Add({ PrincipledHair }, EmitPrincipledHair);
		registry.Add({ SpecularBSDF }, EmitSpecularBSDF);
		registry.Add({ HoldoutShader }, EmitHoldoutShader);
		registry.Add({ PrincipledVolume, VolumeAbsorption, VolumeScatter }, EmitPrincipledVolume);
		registry.Add({ ShaderToRGB }, EmitShaderToRGB);
	}

}
