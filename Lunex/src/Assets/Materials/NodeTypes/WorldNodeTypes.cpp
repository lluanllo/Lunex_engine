#include "stpch.h"
#include "WorldNodeTypes.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

#include <sstream>

namespace Lunex::WorldNodes {

	namespace {
		using namespace Graph;
		using namespace MaterialGraph::NodeTypes;

		void RegisterWorldTypes(NodeTypeRegistrar& reg) {
			auto& output = reg(WorldNodes::Output, "World Output", "Output", kOutput, 150.0f, [](Node& n) {
				n.Inputs = { Implicit("Surface", PinType::Shader), Implicit("Volume", PinType::Shader), Implicit("Clouds", PinType::Shader) };
			});
			output.Unique = true;
			output.Description = "What the world shows behind everything and the light it gives";

			reg(WorldNodes::Background, "Background", "Shader", kShader, 150.0f, [](Node& n) {
				n.Inputs = { C("Color", glm::vec4(0.05f, 0.05f, 0.05f, 1.0f)), F("Strength", 1.0f, 0.0f, 10.0f) };
				n.Outputs = { Out("Background", PinType::Shader) };
			}).Description = "Light from every direction: a color, a texture or a sky";

			auto& environment = reg(WorldNodes::EnvironmentTexture, "Environment Texture", "Texture", kTexture, 240.0f, [](Node& n) {
				n.Inputs = { Implicit("Vector", PinType::Vec3), C("Tint", glm::vec4(1.0f)) };
				n.Outputs = { Out("Color", PinType::Color) };
				n.Properties[RotationProperty] = "0";
				n.Properties[BlurProperty] = "0";
				n.Properties[ImageProperty] = "";
			});
			environment.Numbers = { { RotationProperty, -180.0f, 180.0f }, { BlurProperty, 0.0f, 1.0f } };
			environment.Description = "An HDRI image around the scene (drop a .hdr from the Content Browser). Vector: the direction "
				"looked at (unlinked: the direction of the view)";

			auto& volume = reg(WorldNodes::Volume, "World Volume", "Shader", kShader, 190.0f, [](Node& n) {
				n.Inputs = { C("Color", glm::vec4(0.85f, 0.88f, 0.92f, 1.0f)), F("Density", 0.02f, 0.0f, 1.0f), F("Anisotropy", 0.4f, -0.95f, 0.95f),
					C("Absorption", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), C("Emission", glm::vec4(1.0f)), F("Emission Strength", 0.0f, 0.0f, 10.0f),
					F("Height", 0.0f, -1000.0f, 1000.0f), F("Falloff", 0.15f, 0.0f, 5.0f), F("Distance", 300.0f, 1.0f, 100000.0f) };
				n.Outputs = { Out("Volume", PinType::Shader) };
			});
			volume.Description = "A medium filling the world (fog, haze, dust): light scatters in it and shafts form behind objects. "
				"Full density below Height, thinning above it by Falloff. Its inputs are values (RGB nodes too), not textures";

			auto& day = reg(WorldNodes::DaySky, "Day Night Sky", "Texture", kTexture, 210.0f, [](Node& n) {
				n.Outputs = { Out("Color", PinType::Color) };
				n.Inputs = { F("Time", 10.0f, 0.0f, 24.0f), F("Day Length", 0.0f, 0.0f, 1440.0f), F("Day of Year", 172.0f, 1.0f, 365.0f),
					F("Latitude", 40.0f, -90.0f, 90.0f), F("North", 0.0f, -180.0f, 180.0f),
					P(F("Sun Intensity", 4.0f, 0.0f, 50.0f), "Sun"), P(F("Sun Size", 0.545f, 0.1f, 20.0f), "Sun"),
					P(F("Air", 1.0f, 0.0f, 10.0f), "Air"), P(F("Dust", 1.0f, 0.0f, 10.0f), "Air"), P(F("Ozone", 1.0f, 0.0f, 10.0f), "Air"), C("Ground", glm::vec4(0.3f, 0.3f, 0.3f, 1.0f)),
					P(F("Moon Phase", 0.5f, 0.0f, 1.0f), "Night"), P(F("Moon Light", 0.15f, 0.0f, 5.0f), "Night"), P(F("Moon Size", 1.0f, 0.1f, 20.0f), "Night"),
					P(F("Stars", 1.0f, 0.0f, 10.0f), "Night"), P(F("Star Amount", 0.5f, 0.0f, 1.0f), "Night"), P(F("Milky Way", 1.0f, 0.0f, 10.0f), "Night"), P(F("Night Light", 1.0f, 0.0f, 20.0f), "Night"),
					C(SunInput, glm::vec4(0.4f, 0.7f, 0.6f, 5.0f)), C(MoonInput, glm::vec4(-0.4f, -0.7f, -0.6f, 0.0f)) };
				n.Properties[SunFromProperty] = SunFromTime;
				n.Properties[LightsSceneProperty] = "1";
			});
			day.Unique = true;
			day.Enums = { { SunFromProperty, { SunFromTime, SunFromLight } } };
			day.Toggles = { LightsSceneProperty };
			day.PinVisible = [](const Node& n, const Pin& p) {
				if (p.Name == SunInput || p.Name == MoonInput) return false;
				const auto from = n.Properties.find(SunFromProperty);
				const bool byLight = from != n.Properties.end() && from->second == SunFromLight;
				return !byLight || (p.Name != "Time" && p.Name != "Day Length" && p.Name != "Sun Intensity");
			};
			day.Description = "The sky at an hour of the day: air, sun, moon and stars. It turns and colors the sun light of the scene (Light the "
				"Scene), or follows it (Sun From: Sun Light). Day Length: minutes a day lasts while the game runs, 0 stays at Time. "
				"Its inputs are values, not textures";

			auto& clouds = reg(WorldNodes::Clouds, "Volumetric Clouds", "Shader", kShader, 200.0f, [](Node& n) {
				n.Outputs = { Out("Clouds", PinType::Shader) };
				n.Inputs = { F("Coverage", 0.45f, 0.0f, 1.0f), F("Cloud Type", 0.6f, 0.0f, 1.0f), F("Density", 1.0f, 0.0f, 10.0f), F("Cirrus", 0.3f, 0.0f, 1.0f),
					P(F("Altitude", 1500.0f, 50.0f, 20000.0f), "Layer"), P(F("Thickness", 2500.0f, 100.0f, 20000.0f), "Layer"),
					P(F("Shape Scale", 6.0f, 0.5f, 100.0f), "Layer"), P(F("Weather Scale", 40.0f, 1.0f, 500.0f), "Layer"), P(F("Detail", 0.35f, 0.0f, 1.0f), "Layer"),
					P(F("Wind X", 12.0f, -200.0f, 200.0f), "Wind"), P(F("Wind Z", 4.0f, -200.0f, 200.0f), "Wind"), C("Color", glm::vec4(1.0f)),
					P(F("Absorption", 0.35f, 0.0f, 1.0f), "Light"), P(C("Absorption Color", glm::vec4(0.62f, 0.7f, 0.82f, 1.0f)), "Light"), P(F("Variation", 0.4f, 0.0f, 1.0f), "Light"),
					P(F("Shadow", 0.8f, 0.0f, 1.0f), "Light"), P(F("Haze", 60.0f, 1.0f, 500.0f), "Light"), P(F("Ground Height", 0.0f, -10000.0f, 10000.0f), "Place"), P(F("Seed", 0.0f, 0.0f, 10000.0f), "Place"),
					P(F("Lightning", 0.0f, 0.0f, 40.0f), "Storm"), P(F("Lightning Power", 1.0f, 0.0f, 10.0f), "Storm"), P(F("Thunder", 1.0f, 0.0f, 4.0f), "Storm"),
					P(F("Map Size", 20.0f, 0.1f, 500.0f), "Map"), P(F("Map X", 0.0f, -1000000.0f, 1000000.0f), "Map"), P(F("Map Z", 0.0f, -1000000.0f, 1000000.0f), "Map") };
				n.Properties[ImageProperty] = "";   // the painted map (Scene/World/WorldCloudMap.cpp)
			});
			clouds.Unique = true;
			clouds.Description = "A layer of clouds over the world, to look at from the ground, fly through or see from above. Cloud Type: 0 stratus, 1 tall "
				"cumulus. Absorption: the light lost inside, with the color of what is left; Variation: how much one cloud differs from another. Altitude and Thickness in meters, scales and Haze in kilometers. Lightning: strikes per minute while the game runs. Into Clouds of the World Output; Vulkan only. "
				"Its inputs are values, not textures";

			auto& rgb = reg(WorldNodes::RGB, "RGB", "Input", kInput, 140.0f, [](Node& n) {
				n.Value = glm::vec4(0.5f, 0.5f, 0.5f, 1.0f);
				n.Outputs = { Out("Color", PinType::Color) };
			});
			rgb.HiddenInMenu = true;   // first version of the World graph; the menus offer the material RGB
		}

		// The shading nodes a world can use: everything that computes a value, and the shaders that only emit or combine
		bool WorksInWorld(const NodeTypeInfo& info) {
			if (info.Category == "Output" || info.Category == "Legacy") return false;
			if (info.TypeName == MaterialGraph::EnvironmentTexture) return false;   // the world has its own (rotation, blur, tint)
			if (info.Category == "Shader")
				return info.TypeName == MaterialGraph::EmissionShader || info.TypeName == MaterialGraph::MixShader || info.TypeName == MaterialGraph::AddShader;
			return true;
		}

		NodeRegistry Build() {
			NodeRegistry registry;
			NodeTypeRegistrar reg(registry);
			RegisterWorldTypes(reg);
			const NodeRegistry& shading = MaterialGraph::GetRegistry();
			for (const std::string& type : shading.GetOrder())
				if (const NodeTypeInfo* info = shading.Get(type); info && WorksInWorld(*info) && !registry.Get(type)) registry.Register(*info);
			return registry;
		}
	}

	float GetFloat(const Graph::Node& node, const char* key, float fallback) {
		auto it = node.Properties.find(key);
		if (it == node.Properties.end() || it->second.empty()) return fallback;
		try { return std::stof(it->second); }
		catch (...) { return fallback; }
	}

	void SetFloat(Graph::Node& node, const char* key, float value) {
		std::ostringstream text;
		text << value;
		node.Properties[key] = text.str();
	}

	const Graph::NodeRegistry& Registry() {
		static const Graph::NodeRegistry registry = Build();
		return registry;
	}

}
