#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Texture nodes: image textures and the procedural ones

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterTextureNodeTypes(NodeTypeRegistrar& reg) {
		auto& img = reg(ImageTexture, "Image Texture", "Texture", kTexture, 240.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Alpha", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3) };
			n.Properties["Path"] = "";
			n.Properties["Interpolation"] = "Linear";
			n.Value.x = 0.0f;   // box projection blend
			// "Color Space" is left unset on purpose: guessed from the file name until the user picks one
		});
		img.Enums = {
			{ "Interpolation", { "Linear", "Closest", "Cubic" } },
			{ "Projection", { "Flat", "Box", "Sphere", "Tube" } },
			{ "Extension", { "Repeat", "Extend", "Clip", "Mirror" } },
			{ "Color Space", { "sRGB", "Linear Rec.709", "Non-Color" } },
			{ "Alpha", { "Straight", "Premultiplied", "Channel Packed", "None" } },
		};
		img.Description = "Color Space: sRGB for colors (albedo, emission), Non-Color for data (normal, roughness, metallic, AO, height, packed ORM)";
		auto& noise = reg(NoiseTexture, "Noise Texture", "Texture", kTexture, 170.0f, [](Node& n) {
			n.Outputs = { Out("Fac", PinType::Float), Out("Color", PinType::Color) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("W", 0.0f), F("Scale", 5.0f), F("Detail", 2.0f, 0.0f, 15.0f), F("Roughness", 0.5f, 0.0f, 1.0f),
				F("Lacunarity", 2.0f, 0.0f, 0.0f), F("Offset", 0.0f), F("Gain", 1.0f), F("Distortion", 0.0f) };
			n.Properties["Dimensions"] = "3D";
			n.Properties["Type"] = "fBM";
			n.Properties["Normalize"] = "1";
		});
		noise.Enums = { { "Dimensions", { "1D", "2D", "3D", "4D" } }, { "Type", { "Multifractal", "Ridged Multifractal", "Hybrid Multifractal", "fBM", "Hetero Terrain" } } };
		noise.Toggles = { "Normalize" };
		noise.PinVisible = [](const Node& n, const Pin& p) {
			const std::string d = Prop(n, "Dimensions", "3D"), t = Prop(n, "Type", "fBM");
			if (p.Name == "W") return d == "1D" || d == "4D";
			if (p.Name == "Vector") return d != "1D";
			if (p.Name == "Offset") return t == "Ridged Multifractal" || t == "Hybrid Multifractal" || t == "Hetero Terrain";
			if (p.Name == "Gain") return t == "Ridged Multifractal" || t == "Hybrid Multifractal";
			return true;
		};
		auto& voronoi = reg(VoronoiTexture, "Voronoi Texture", "Texture", kTexture, 180.0f, [](Node& n) {
			n.Outputs = { Out("Distance", PinType::Float), Out("Color", PinType::Color), Out("Position", PinType::Vec3), Out("W", PinType::Float), Out("Radius", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("W", 0.0f), F("Scale", 5.0f), F("Detail", 0.0f, 0.0f, 15.0f), F("Roughness", 0.5f, 0.0f, 1.0f),
				F("Lacunarity", 2.0f), F("Smoothness", 1.0f, 0.0f, 1.0f), F("Exponent", 0.5f, 0.0f, 32.0f), F("Randomness", 1.0f, 0.0f, 1.0f) };
			n.Properties["Dimensions"] = "3D";
			n.Properties["Feature"] = "F1";
			n.Properties["Distance"] = "Euclidean";
			n.Properties["Normalize"] = "0";
		});
		voronoi.Enums = { { "Dimensions", { "1D", "2D", "3D", "4D" } }, { "Feature", { "F1", "F2", "Smooth F1", "Distance to Edge", "N-Sphere Radius" } },
			{ "Distance", { "Euclidean", "Manhattan", "Chebychev", "Minkowski" } } };
		voronoi.Toggles = { "Normalize" };
		voronoi.PinVisible = [](const Node& n, const Pin& p) {
			const std::string d = Prop(n, "Dimensions", "3D"), f = Prop(n, "Feature", "F1"), m = Prop(n, "Distance", "Euclidean");
			if (p.Name == "W") return d == "1D" || d == "4D";
			if (p.Name == "Vector") return d != "1D";
			if (p.Name == "Smoothness") return f == "Smooth F1";
			if (p.Name == "Exponent") return m == "Minkowski";
			if (p.Name == "Radius") return f == "N-Sphere Radius";
			if (p.Name == "Color" || p.Name == "Position") return f != "Distance to Edge" && f != "N-Sphere Radius";
			return true;
		};
		auto& wave = reg(WaveTexture, "Wave Texture", "Texture", kTexture, 170.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Scale", 5.0f), F("Distortion", 0.0f), F("Detail", 2.0f, 0.0f, 15.0f), F("Detail Scale", 1.0f),
				F("Detail Roughness", 0.5f, 0.0f, 1.0f), F("Phase Offset", 0.0f) };
			n.Properties["Type"] = "Bands";
			n.Properties["Direction"] = "X";
			n.Properties["Profile"] = "Sine";
		});
		wave.Enums = { { "Type", { "Bands", "Rings" } }, { "Direction", { "X", "Y", "Z", "Diagonal" } }, { "Profile", { "Sine", "Saw", "Triangle" } } };
		reg(CheckerTexture, "Checker Texture", "Texture", kTexture, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), C("Color1", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), C("Color2", glm::vec4(0.2f, 0.2f, 0.2f, 1.0f)), F("Scale", 5.0f) };
		});
		auto& grad = reg(GradientTexture, "Gradient Texture", "Texture", kTexture, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3) };
			n.Properties["Type"] = "Linear";
		});
		grad.Enums = { { "Type", { "Linear", "Quadratic", "Easing", "Diagonal", "Spherical", "Quadratic Sphere", "Radial" } } };
		auto& brick = reg(BrickTexture, "Brick Texture", "Texture", kTexture, 180.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), C("Color1", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), C("Color2", glm::vec4(0.2f, 0.2f, 0.2f, 1.0f)),
				C("Mortar", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), F("Scale", 5.0f), F("Mortar Size", 0.02f, 0.0f, 0.125f), F("Mortar Smooth", 0.1f, 0.0f, 1.0f),
				F("Bias", 0.0f, -1.0f, 1.0f), F("Brick Width", 0.5f, 0.01f, 100.0f), F("Row Height", 0.25f, 0.01f, 100.0f) };
			n.Properties["Offset"] = "0.5";
			n.Properties["Offset Frequency"] = "2";
			n.Properties["Squash"] = "1.0";
			n.Properties["Squash Frequency"] = "2";
		});
		brick.Description = "Offset / Squash (and their frequencies) are edited in the node details";
		auto& env = reg(EnvironmentTexture, "Environment Texture", "Texture", kTexture, 240.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { Implicit("Vector", PinType::Vec3) };
			n.Properties["Path"] = "";
			n.Properties["Projection"] = "Equirectangular";
		});
		env.Enums = { { "Interpolation", { "Linear", "Closest", "Cubic" } }, { "Projection", { "Equirectangular", "Mirror Ball" } }, { "Color Space", { "sRGB", "Linear Rec.709", "Non-Color" } } };
		auto& gabor = reg(GaborTexture, "Gabor Texture", "Texture", kTexture, 170.0f, [](Node& n) {
			n.Outputs = { Out("Value", PinType::Float), Out("Phase", PinType::Float), Out("Intensity", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Scale", 5.0f), F("Frequency", 2.0f), F("Anisotropy", 1.0f, 0.0f, 1.0f),
				F("Orientation", 0.785398f), V("Orientation 3D", glm::vec3(1.414214f, 1.414214f, 0.0f)) };
			n.Properties["Type"] = "2D";
		});
		gabor.Enums = { { "Type", { "2D", "3D" } } };
		gabor.PinVisible = [](const Node& n, const Pin& p) {
			const bool is3D = Prop(n, "Type", "2D") == "3D";
			if (p.Name == "Orientation") return !is3D;
			if (p.Name == "Orientation 3D") return is3D;
			return true;
		};
		reg(IESTexture, "IES Texture", "Texture", kTexture, 160.0f, [](Node& n) {
			n.Outputs = { Out("Fac", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Strength", 1.0f) };
			n.Properties["Path"] = "";
		}).Description = "Light profiles: used on lights; on surfaces it returns Strength";
		reg(MagicTexture, "Magic Texture", "Texture", kTexture, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Scale", 5.0f), F("Distortion", 1.0f) };
			n.Properties["Depth"] = "2";
		}).Description = "Depth (0-10) is edited in the node details";
		reg(PointDensityTexture, "Point Density", "Texture", kTexture, 160.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color), Out("Density", PinType::Float) };
			n.Inputs = { Implicit("Vector", PinType::Vec3) };
		}).Description = "Cycles only (particle / vertex density): returns 0";
		auto& sky = reg(SkyTexture, "Sky Texture", "Texture", kTexture, 180.0f, [](Node& n) {
			n.Outputs = { Out("Color", PinType::Color) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Sun Size", 0.545f, 0.0f, 90.0f), F("Sun Intensity", 1.0f), F("Sun Elevation", 15.0f, -90.0f, 90.0f),
				F("Sun Rotation", 0.0f, 0.0f, 360.0f), F("Altitude", 0.0f), F("Air", 1.0f, 0.0f, 10.0f), F("Dust", 1.0f, 0.0f, 10.0f), F("Ozone", 1.0f, 0.0f, 10.0f) };
			n.Properties["Sky Type"] = "Nishita";
			n.Properties["Sun Disc"] = "1";
		});
		sky.Enums = { { "Sky Type", { "Nishita", "Preetham", "Hosek / Wilkie" } } };
		sky.Toggles = { "Sun Disc" };
		auto& white = reg(WhiteNoiseTexture, "White Noise Texture", "Texture", kTexture, 160.0f, [](Node& n) {
			n.Outputs = { Out("Value", PinType::Float), Out("Color", PinType::Color) };
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("W", 0.0f) };
			n.Properties["Dimensions"] = "3D";
		});
		white.Enums = { { "Dimensions", { "1D", "2D", "3D", "4D" } } };
		white.PinVisible = [](const Node& n, const Pin& p) {
			const std::string d = Prop(n, "Dimensions", "3D");
			if (p.Name == "W") return d == "1D" || d == "4D";
			if (p.Name == "Vector") return d != "1D";
			return true;
		};

		const_cast<NodeTypeInfo*>(reg.Registry().Get(BrickTexture))->Numbers = { { "Offset", 0.0f, 1.0f, false }, { "Offset Frequency", 1.0f, 99.0f, true },
			{ "Squash", 0.0f, 99.0f, false }, { "Squash Frequency", 1.0f, 99.0f, true } };

		const_cast<NodeTypeInfo*>(reg.Registry().Get(MagicTexture))->Numbers = { { "Depth", 0.0f, 10.0f, true } };
	}

}
