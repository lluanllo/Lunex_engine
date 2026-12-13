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
				n.Inputs = { Implicit("Surface", PinType::Shader), Implicit("Volume", PinType::Shader) };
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
