#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Shader nodes (closures): Principled, Diffuse, Glossy, Glass, Emission, volumes...

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterShaderNodeTypes(NodeTypeRegistrar& reg) {
		auto& principled = reg(PrincipledBSDF, "Principled BSDF", "Shader", kShader, 250.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = {
				C("Base Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)),
				F("Metallic", 0.0f, 0.0f, 1.0f),
				F("Roughness", 0.5f, 0.0f, 1.0f),
				F("IOR", 1.5f, 1.0f, 3.0f),
				F("Alpha", 1.0f, 0.0f, 1.0f),
				Implicit("Normal", PinType::Vec3),
				F("Ambient Occlusion", 1.0f, 0.0f, 1.0f),
				P(Labeled(F("Subsurface Weight", 0.0f, 0.0f, 1.0f), "Weight"), "Subsurface"),
				P(Labeled(V("Subsurface Radius", glm::vec3(1.0f, 0.2f, 0.1f)), "Radius"), "Subsurface"),
				P(Labeled(F("Subsurface Scale", 0.05f, 0.0f, 0.0f), "Scale"), "Subsurface"),
				P(Labeled(F("Subsurface IOR", 1.4f, 1.0f, 3.8f), "IOR"), "Subsurface"),
				P(Labeled(F("Subsurface Anisotropy", 0.0f, 0.0f, 1.0f), "Anisotropy"), "Subsurface"),
				P(C("Subsurface Color", glm::vec4(1.0f, 0.35f, 0.25f, 1.0f)), "Subsurface"),
				P(Labeled(F("Specular", 0.5f, 0.0f, 1.0f), "IOR Level"), "Specular"),
				P(Labeled(C("Specular Tint", glm::vec4(1.0f)), "Tint"), "Specular"),
				P(F("Anisotropic", 0.0f, 0.0f, 1.0f), "Specular"),
				P(F("Anisotropic Rotation", 0.0f, 0.0f, 1.0f), "Specular"),
				P(Implicit("Tangent", PinType::Vec3), "Specular"),
				P(Labeled(F("Transmission Weight", 0.0f, 0.0f, 1.0f), "Weight"), "Transmission"),
				P(Labeled(F("Coat Weight", 0.0f, 0.0f, 1.0f), "Weight"), "Coat"),
				P(Labeled(F("Coat Roughness", 0.03f, 0.0f, 1.0f), "Roughness"), "Coat"),
				P(Labeled(F("Coat IOR", 1.5f, 1.0f, 4.0f), "IOR"), "Coat"),
				P(Labeled(C("Coat Tint", glm::vec4(1.0f)), "Tint"), "Coat"),
				P(Labeled(Implicit("Coat Normal", PinType::Vec3), "Normal"), "Coat"),
				P(Labeled(F("Sheen Weight", 0.0f, 0.0f, 1.0f), "Weight"), "Sheen"),
				P(Labeled(F("Sheen Roughness", 0.5f, 0.0f, 1.0f), "Roughness"), "Sheen"),
				P(Labeled(C("Sheen Tint", glm::vec4(1.0f)), "Tint"), "Sheen"),
				P(Labeled(C("Emission Color", glm::vec4(1.0f)), "Color"), "Emission"),
				P(Labeled(F("Emission Strength", 0.0f, 0.0f, 0.0f), "Strength"), "Emission"),
				P(Labeled(F("Thin Film Thickness", 0.0f, 0.0f, 100000.0f), "Thickness"), "Thin Film"),
				P(Labeled(F("Thin Film IOR", 1.33f, 1.0f, 3.0f), "IOR"), "Thin Film"),
			};
			n.Properties["Distribution"] = "Multiscatter GGX";
			n.Properties["Subsurface Method"] = "Random Walk";
		});
		principled.Enums = { { "Distribution", { "GGX", "Multiscatter GGX" } }, { "Subsurface Method", { "Christensen-Burley", "Random Walk", "Random Walk (Skin)" } } };
		principled.Description = "Blender 4.x Principled BSDF: base, IOR, alpha, subsurface, specular, transmission, coat, sheen, emission, thin film";
		reg(EmissionShader, "Emission", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("Emission", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), F("Strength", 1.0f) };
		});
		reg(MixShader, "Mix Shader", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("Shader", PinType::Shader) };
			n.Inputs = { F("Fac", 0.5f, 0.0f, 1.0f), Labeled(Implicit("Shader A", PinType::Shader), "Shader"), Labeled(Implicit("Shader B", PinType::Shader), "Shader") };
		});
		reg(AddShader, "Add Shader", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("Shader", PinType::Shader) };
			n.Inputs = { Labeled(Implicit("Shader A", PinType::Shader), "Shader"), Labeled(Implicit("Shader B", PinType::Shader), "Shader") };
		});
		reg(DiffuseBSDF, "Diffuse BSDF", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Roughness", 0.0f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3) };
		});
		auto& glossy = reg(GlossyBSDF, "Glossy BSDF", "Shader", kShader, 170.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Roughness", 0.5f, 0.0f, 1.0f), F("Anisotropy", 0.0f, -1.0f, 1.0f),
				F("Rotation", 0.0f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3), Implicit("Tangent", PinType::Vec3) };
			n.Properties["Distribution"] = "Multiscatter GGX";
		});
		glossy.Enums = { { "Distribution", { "Sharp", "Beckmann", "GGX", "Ashikhmin-Shirley", "Multiscatter GGX" } } };
		auto& metallic = reg(MetallicBSDF, "Metallic BSDF", "Shader", kShader, 180.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Base Color", glm::vec4(0.617f, 0.577f, 0.540f, 1.0f)), C("Edge Tint", glm::vec4(0.695f, 0.726f, 0.770f, 1.0f)),
				F("Roughness", 0.5f, 0.0f, 1.0f), F("Anisotropy", 0.0f, -1.0f, 1.0f), F("Rotation", 0.0f, 0.0f, 1.0f),
				Implicit("Normal", PinType::Vec3), Implicit("Tangent", PinType::Vec3) };
			n.Properties["Fresnel Type"] = "F82 Tint";
		});
		metallic.Enums = { { "Fresnel Type", { "Physical Conductor", "F82 Tint" } }, { "Distribution", { "Beckmann", "GGX", "Multiscatter GGX" } } };
		auto& glass = reg(GlassBSDF, "Glass BSDF", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), F("Roughness", 0.0f, 0.0f, 1.0f), F("IOR", 1.5f, 1.0f, 3.0f), Implicit("Normal", PinType::Vec3) };
			n.Properties["Distribution"] = "Multiscatter GGX";
		});
		glass.Enums = { { "Distribution", { "Sharp", "Beckmann", "GGX", "Multiscatter GGX" } } };
		glass.Description = "Reflection + refraction (IOR). Rendered in the sorted transparent pass with screen-space refraction";
		reg(RefractionBSDF, "Refraction BSDF", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), F("Roughness", 0.0f, 0.0f, 1.0f), F("IOR", 1.45f, 1.0f, 3.0f), Implicit("Normal", PinType::Vec3) };
		});
		reg(TransparentBSDF, "Transparent BSDF", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(1.0f)) };
		}).Description = "Light passes straight through, tinted by Color (mix with another shader for partial transparency)";
		reg(TranslucentBSDF, "Translucent BSDF", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), Implicit("Normal", PinType::Vec3) };
		}).Description = "Diffuse light transmitted through thin surfaces (leaves, paper, cloth)";
		reg(SubsurfaceBSDF, "Subsurface Scattering", "Shader", kShader, 180.0f, [](Node& n) {
			n.Outputs = { Out("BSSRDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Scale", 0.05f), V("Radius", glm::vec3(1.0f, 0.2f, 0.1f)),
				F("IOR", 1.4f, 1.0f, 3.8f), F("Roughness", 1.0f, 0.0f, 1.0f), F("Anisotropy", 0.0f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3) };
		});
		reg(SheenBSDF, "Sheen BSDF", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Roughness", 0.5f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3) };
		});
		auto& toon = reg(ToonBSDF, "Toon BSDF", "Shader", kShader, 150.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Size", 0.5f, 0.0f, 1.0f), F("Smooth", 0.0f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3) };
			n.Properties["Component"] = "Diffuse";
		});
		toon.Enums = { { "Component", { "Diffuse", "Glossy" } } };
		reg(HairBSDF, "Hair BSDF", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Offset", 0.0f), F("Roughness U", 0.1f, 0.0f, 1.0f), F("Roughness V", 1.0f, 0.0f, 1.0f), Implicit("Tangent", PinType::Vec3) };
		});
		reg(PrincipledHair, "Principled Hair BSDF", "Shader", kShader, 190.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.017513f, 0.005763f, 0.002059f, 1.0f)), F("Melanin", 0.8f, 0.0f, 1.0f), F("Melanin Redness", 1.0f, 0.0f, 1.0f),
				C("Tint", glm::vec4(1.0f)), F("Roughness", 0.3f, 0.0f, 1.0f), F("Radial Roughness", 0.3f, 0.0f, 1.0f), F("Coat", 0.0f, 0.0f, 1.0f), F("IOR", 1.55f, 0.0f, 3.0f) };
		});
		reg(SpecularBSDF, "Specular BSDF", "Shader", kShader, 190.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Base Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), C("Specular", glm::vec4(0.03f, 0.03f, 0.03f, 1.0f)), F("Roughness", 0.2f, 0.0f, 1.0f),
				C("Emissive Color", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), F("Transparency", 0.0f, 0.0f, 1.0f), Implicit("Normal", PinType::Vec3),
				F("Clear Coat", 0.0f, 0.0f, 1.0f), F("Clear Coat Roughness", 0.0f, 0.0f, 1.0f), Implicit("Clear Coat Normal", PinType::Vec3), F("Ambient Occlusion", 1.0f, 0.0f, 1.0f) };
		}).Description = "EEVEE specular workflow";
		reg(HoldoutShader, "Holdout", "Shader", kShader, 140.0f, [](Node& n) {
			n.Outputs = { Out("Holdout", PinType::Shader) };
			n.Inputs = { F("Weight", 1.0f, 0.0f, 1.0f) };
		});
		reg(RayPortalBSDF, "Ray Portal BSDF", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("BSDF", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(1.0f)), Implicit("Position", PinType::Vec3), Implicit("Direction", PinType::Vec3) };
		}).Description = "Cycles only: rendered as a transparent surface in the realtime viewport";
		reg(PrincipledVolume, "Principled Volume", "Shader", kShader, 190.0f, [](Node& n) {
			n.Outputs = { Out("Volume", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)), F("Density", 1.0f), F("Anisotropy", 0.0f, -1.0f, 1.0f),
				C("Absorption Color", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), F("Emission Strength", 0.0f), C("Emission Color", glm::vec4(1.0f)),
				F("Blackbody Intensity", 0.0f, 0.0f, 1.0f), C("Blackbody Tint", glm::vec4(1.0f)), F("Temperature", 1000.0f) };
		}).Description = "Rendered by the path tracer (connect to Material Output > Volume)";
		reg(VolumeAbsorption, "Volume Absorption", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("Volume", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Density", 1.0f) };
		});
		reg(VolumeScatter, "Volume Scatter", "Shader", kShader, 160.0f, [](Node& n) {
			n.Outputs = { Out("Volume", PinType::Shader) };
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), F("Density", 1.0f), F("Anisotropy", 0.0f, -1.0f, 1.0f) };
		});
	}

}
