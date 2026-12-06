#include "stpch.h"
#include "World.h"
#include "WorldNodes.h"

#include "Renderer/SkyboxRenderer.h"
#include "Serialization/YamlMath.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>


namespace Lunex {

	using Graph::Node;
	using Graph::Pin;

	World& World::Get() {
		static World world;
		return world;
	}

	World::World() : m_Graph(std::make_shared<Graph::NodeGraph>(&WorldNodes::Registry())) {
		Reset();
	}

	void World::SetEnabled(bool enabled) {
		m_Enabled = enabled;
		SkyboxRenderer::SetEnabled(enabled);
	}

	void World::Reset() {
		Graph::NodeGraph graph(&WorldNodes::Registry());
		const Graph::ID output = graph.AddNode(WorldNodes::Output, glm::vec2(300.0f, 0.0f))->NodeID;
		Node* background = graph.AddNode(WorldNodes::Background, glm::vec2(0.0f, 0.0f));
		graph.Connect(background->FindOutput("Background")->PinID, graph.FindNode(output)->FindInput("Surface")->PinID);
		// Replaced in place: the version keeps growing and open editors see the new nodes
		m_Graph->FromText(graph.ToText());
	}

	// ------------------------------------------------------------------------
	// Evaluation
	// ------------------------------------------------------------------------

	Graph::Node* World::FindBackground() {
		Node* output = m_Graph->FindNodeByType(WorldNodes::Output);
		if (!output) return nullptr;
		const Pin* surface = output->FindInput("Surface");
		if (!surface) return nullptr;
		const Node* source = m_Graph->GetSource(surface->PinID).first;
		return source ? m_Graph->FindNode(source->NodeID) : nullptr;
	}

	Graph::Node* World::FindEnvironmentTexture() {
		Node* background = FindBackground();
		if (!background || background->TypeName != WorldNodes::Background) return nullptr;
		const Node* source = m_Graph->GetSource(background->FindInput("Color")->PinID).first;
		if (!source || source->TypeName != WorldNodes::EnvironmentTexture) return nullptr;
		return m_Graph->FindNode(source->NodeID);
	}

	WorldDescription World::Evaluate() const {
		WorldDescription world;
		World& self = const_cast<World&>(*this);
		const Node* background = self.FindBackground();
		if (!background || background->TypeName != WorldNodes::Background) {
			world.Color = glm::vec3(0.0f);   // nothing into the Surface: black, as in Blender
			return world;
		}
		const Pin* color = background->FindInput("Color");
		const Pin* strength = background->FindInput("Strength");
		world.Strength = strength ? strength->DefaultValue.x : 1.0f;
		world.Color = glm::vec3(color->DefaultValue);

		const auto [source, sourcePin] = m_Graph->GetSource(color->PinID);
		if (!source) return world;
		if (source->TypeName == WorldNodes::RGB) {
			world.Color = glm::vec3(source->Value);
		}
		else if (source->TypeName == WorldNodes::EnvironmentTexture) {
			auto image = source->Properties.find(WorldNodes::ImageProperty);
			world.HDRIPath = image != source->Properties.end() ? image->second : std::string();
			world.Rotation = WorldNodes::GetFloat(*source, WorldNodes::RotationProperty);
			world.Blur = WorldNodes::GetFloat(*source, WorldNodes::BlurProperty);
			if (const Pin* tint = source->FindInput("Tint")) {
				world.Tint = glm::vec3(tint->DefaultValue);
				const Node* tintSource = m_Graph->GetSource(tint->PinID).first;
				if (tintSource && tintSource->TypeName == WorldNodes::RGB) world.Tint = glm::vec3(tintSource->Value);
			}
		}
		return world;
	}

	void World::ApplyIfChanged() {
		if (m_Graph->GetVersion() != m_AppliedVersion) Apply();
	}

	void World::Apply() {
		m_AppliedVersion = m_Graph->GetVersion();
		const WorldDescription world = Evaluate();
		SkyboxRenderer::SetEnabled(m_Enabled);
		if (world.HDRIPath != m_AppliedHDRI || (!world.HDRIPath.empty() && !SkyboxRenderer::HasEnvironmentLoaded())) {
			m_AppliedHDRI = world.HDRIPath;
			if (world.HDRIPath.empty()) SkyboxRenderer::LoadHDRI("");
			else if (!SkyboxRenderer::LoadHDRI(world.HDRIPath)) LNX_LOG_WARN("World: cannot load the HDRI {0}", world.HDRIPath);
		}
		if (!world.HDRIPath.empty()) {
			SkyboxRenderer::SetIntensity(world.Strength);
			SkyboxRenderer::SetRotation(world.Rotation);
			SkyboxRenderer::SetBlur(world.Blur);
			SkyboxRenderer::SetTint(world.Tint);
		}
		else {
			SkyboxRenderer::SetBackgroundColor(world.Color * world.Strength);
			SkyboxRenderer::ApplyBackgroundClearColor();
		}
	}

	// ------------------------------------------------------------------------
	// Editing helpers
	// ------------------------------------------------------------------------

	Graph::Node* World::EnsureBackground() {
		if (Node* background = FindBackground(); background && background->TypeName == WorldNodes::Background) return background;
		Node* output = m_Graph->FindNodeByType(WorldNodes::Output);
		if (!output) output = m_Graph->AddNode(WorldNodes::Output, glm::vec2(300.0f, 0.0f));
		Node* background = m_Graph->AddNode(WorldNodes::Background, output->Position - glm::vec2(300.0f, 0.0f));
		const Graph::ID from = background->FindOutput("Background")->PinID;
		m_Graph->Connect(from, m_Graph->FindNodeByType(WorldNodes::Output)->FindInput("Surface")->PinID);
		return m_Graph->FindNode(background->NodeID);
	}

	void World::SetHDRI(const std::string& path) {
		Node* environment = FindEnvironmentTexture();
		if (!environment) {
			Node* background = EnsureBackground();
			const Graph::ID backgroundID = background->NodeID;
			const glm::vec2 at = background->Position - glm::vec2(300.0f, 0.0f);
			Node* added = m_Graph->AddNode(WorldNodes::EnvironmentTexture, at);
			const Graph::ID addedID = added->NodeID;
			m_Graph->Connect(added->FindOutput("Color")->PinID, m_Graph->FindNode(backgroundID)->FindInput("Color")->PinID);
			environment = m_Graph->FindNode(addedID);
		}
		environment->Properties[WorldNodes::ImageProperty] = path;
		m_Graph->Touch();
	}

	void World::ClearHDRI() {
		if (Node* environment = FindEnvironmentTexture()) {
			m_Graph->RemoveNode(environment->NodeID);
			m_Graph->Touch();
		}
	}

	// ------------------------------------------------------------------------
	// Serialization
	// ------------------------------------------------------------------------

	void World::Serialize(YAML::Emitter& out) const {
		out << YAML::BeginMap;
		out << YAML::Key << "Enabled" << YAML::Value << m_Enabled;
		out << YAML::Key << "Graph" << YAML::Value;
		m_Graph->Serialize(out);
		out << YAML::EndMap;
	}

	bool World::Deserialize(const YAML::Node& node) {
		if (!node || !node.IsMap()) return false;
		m_Enabled = node["Enabled"].as<bool>(true);
		bool loaded = false;
		if (node["Graph"]) {
			YAML::Emitter text;
			text << node["Graph"];
			loaded = m_Graph->FromText(text.c_str());
		}
		if (!loaded) Reset();
		Apply();
		return true;
	}

	void World::FromSkyboxSettings(bool enabled, const std::string& hdri, const glm::vec3& color, float intensity,
		float rotation, const glm::vec3& tint, float blur) {
		Reset();
		m_Enabled = enabled;
		Node* background = FindBackground();
		if (!background) return;
		background->FindInput("Color")->DefaultValue = glm::vec4(color, 1.0f);
		background->FindInput("Strength")->DefaultValue = glm::vec4(hdri.empty() ? 1.0f : intensity);
		if (!hdri.empty()) {
			SetHDRI(hdri);
			Node* environment = FindEnvironmentTexture();
			WorldNodes::SetFloat(*environment, WorldNodes::RotationProperty, rotation);
			WorldNodes::SetFloat(*environment, WorldNodes::BlurProperty, blur);
			environment->FindInput("Tint")->DefaultValue = glm::vec4(tint, 1.0f);
		}
		m_Graph->Touch();
		Apply();
	}

}
