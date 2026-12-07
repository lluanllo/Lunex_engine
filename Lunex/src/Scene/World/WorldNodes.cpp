#include "stpch.h"
#include "WorldNodes.h"

#include <sstream>

namespace Lunex::WorldNodes {

	namespace {
		using namespace Graph;

		Pin Input(const char* name, PinType type, const glm::vec4& value, const glm::vec2& range = glm::vec2(0.0f)) {
			Pin pin;
			pin.Name = name;
			pin.Type = type;
			pin.Kind = PinKind::Input;
			pin.DefaultValue = value;
			pin.Range = range;
			return pin;
		}

		Pin Output(const char* name, PinType type) {
			Pin pin;
			pin.Name = name;
			pin.Type = type;
			pin.Kind = PinKind::Output;
			return pin;
		}

		NodeRegistry Build() {
			NodeRegistry registry;

			NodeTypeInfo output;
			output.TypeName = WorldNodes::Output;
			output.Title = "World Output";
			output.Category = "Output";
			output.Unique = true;
			output.Description = "What the world shows behind everything and the light it gives";
			output.Build = [](Node& node) {
				node.Inputs.push_back(Input("Surface", PinType::Shader, glm::vec4(0.0f)));
				node.Inputs.push_back(Input("Volume", PinType::Shader, glm::vec4(0.0f)));
			};
			registry.Register(output);

			NodeTypeInfo background;
			background.TypeName = WorldNodes::Background;
			background.Title = "Background";
			background.Category = "Shader";
			background.Description = "Light from every direction: a color or an environment texture";
			background.Build = [](Node& node) {
				node.Inputs.push_back(Input("Color", PinType::Color, glm::vec4(0.05f, 0.05f, 0.05f, 1.0f)));
				node.Inputs.push_back(Input("Strength", PinType::Float, glm::vec4(1.0f), glm::vec2(0.0f, 10.0f)));
				node.Outputs.push_back(Output("Background", PinType::Shader));
			};
			registry.Register(background);

			NodeTypeInfo environment;
			environment.TypeName = WorldNodes::EnvironmentTexture;
			environment.Title = "Environment Texture";
			environment.Category = "Texture";
			environment.Description = "An HDRI image around the scene (drop a .hdr from the Content Browser)";
			environment.Numbers = { { RotationProperty, -180.0f, 180.0f }, { BlurProperty, 0.0f, 1.0f } };
			environment.Build = [](Node& node) {
				node.Inputs.push_back(Input("Tint", PinType::Color, glm::vec4(1.0f)));
				node.Outputs.push_back(Output("Color", PinType::Color));
				node.Properties[RotationProperty] = "0";
				node.Properties[BlurProperty] = "0";
				node.Properties[ImageProperty] = "";
			};
			registry.Register(environment);

			NodeTypeInfo volume;
			volume.TypeName = WorldNodes::Volume;
			volume.Title = "World Volume";
			volume.Category = "Shader";
			volume.Description = "A medium filling the world (fog, haze, dust): light scatters in it and shafts form behind objects. "
				"Full density below Height, thinning above it by Falloff";
			volume.Build = [](Node& node) {
				node.Inputs.push_back(Input("Color", PinType::Color, glm::vec4(0.85f, 0.88f, 0.92f, 1.0f)));
				node.Inputs.push_back(Input("Density", PinType::Float, glm::vec4(0.02f), glm::vec2(0.0f, 1.0f)));
				node.Inputs.push_back(Input("Anisotropy", PinType::Float, glm::vec4(0.4f), glm::vec2(-0.95f, 0.95f)));
				node.Inputs.push_back(Input("Absorption", PinType::Color, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)));
				node.Inputs.push_back(Input("Emission", PinType::Color, glm::vec4(1.0f)));
				node.Inputs.push_back(Input("Emission Strength", PinType::Float, glm::vec4(0.0f), glm::vec2(0.0f, 10.0f)));
				node.Inputs.push_back(Input("Height", PinType::Float, glm::vec4(0.0f), glm::vec2(-1000.0f, 1000.0f)));
				node.Inputs.push_back(Input("Falloff", PinType::Float, glm::vec4(0.15f), glm::vec2(0.0f, 5.0f)));
				node.Inputs.push_back(Input("Distance", PinType::Float, glm::vec4(300.0f), glm::vec2(1.0f, 100000.0f)));
				node.Outputs.push_back(Output("Volume", PinType::Shader));
			};
			registry.Register(volume);

			NodeTypeInfo rgb;
			rgb.TypeName = WorldNodes::RGB;
			rgb.Title = "RGB";
			rgb.Category = "Input";
			rgb.Build = [](Node& node) {
				node.Value = glm::vec4(0.5f, 0.5f, 0.5f, 1.0f);
				node.Outputs.push_back(Output("Color", PinType::Color));
			};
			registry.Register(rgb);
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
