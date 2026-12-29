#include "stpch.h"
#include "World.h"
#include "Project/Project.h"
#include "WorldInputs.h"

#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"
#include "Renderer/EnvironmentMap.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Texture.h"
#include "Renderer/WorldSky.h"
#include "Serialization/YamlMath.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <filesystem>


namespace Lunex {

	using Graph::Node;
	using Graph::Pin;
	using namespace WorldInputs;

	World& World::Get() {
		static World world;
		return world;
	}

	World::World() : m_Graph(std::make_shared<Graph::NodeGraph>(&WorldNodes::Registry())), m_SkyRuntime(std::make_unique<MaterialGraph::GraphRuntime>()) {
		Reset();
	}

	World::~World() = default;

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

	Graph::Node* World::FindInto(const char* input, const char* type) {
		Node* output = m_Graph->FindNodeByType(WorldNodes::Output);
		const Pin* pin = output ? output->FindInput(input) : nullptr;
		if (!pin) return nullptr;
		const Node* source = m_Graph->GetSource(pin->PinID).first;
		return source && source->TypeName == type ? m_Graph->FindNode(source->NodeID) : nullptr;
	}

	Graph::Node* World::FindVolume() { return FindInto("Volume", WorldNodes::Volume); }

	std::optional<FogParams> World::EvaluateFog() const {
		const Node* volume = const_cast<World&>(*this).FindVolume();
		if (!volume) return std::nullopt;
		FogParams fog;
		fog.Color = ColorOf(*m_Graph, *volume, "Color", glm::vec3(1.0f));
		fog.Density = FloatOf(*volume, "Density", 0.0f);
		fog.Anisotropy = FloatOf(*volume, "Anisotropy", 0.0f);
		fog.Absorption = ColorOf(*m_Graph, *volume, "Absorption", glm::vec3(0.0f));
		fog.Emission = ColorOf(*m_Graph, *volume, "Emission", glm::vec3(1.0f));
		fog.EmissionStrength = FloatOf(*volume, "Emission Strength", 0.0f);
		fog.Height = FloatOf(*volume, "Height", 0.0f);
		fog.Falloff = FloatOf(*volume, "Falloff", 0.0f);
		fog.Distance = FloatOf(*volume, "Distance", 300.0f);
		return fog;
	}

	WorldDescription World::Evaluate() const {
		WorldDescription world;
		World& self = const_cast<World&>(*this);
		if (const std::optional<FogParams> fog = EvaluateFog()) world.Volume = VolumeMedium::FromFog(*fog);

		// An HDRI file straight into the Background (nothing driving its direction, tint or strength):
		// the sky renderer loads the file at its full size and turns and scales it itself
		const Node* background = self.FindBackground();
		const Node* environment = self.FindEnvironmentTexture();
		if (background && environment && !Linked(*m_Graph, *background, "Strength") && !Linked(*m_Graph, *environment, "Vector")) {
			const Pin* tint = environment->FindInput("Tint");
			const Node* tintSource = tint ? m_Graph->GetSource(tint->PinID).first : nullptr;
			auto image = environment->Properties.find(WorldNodes::ImageProperty);
			if ((!tintSource || IsRGB(tintSource)) && image != environment->Properties.end() && !image->second.empty()) {
				world.HDRIPath = image->second;
				world.Strength = FloatOf(*background, "Strength", 1.0f);
				world.Rotation = WorldNodes::GetFloat(*environment, WorldNodes::RotationProperty);
				world.Blur = WorldNodes::GetFloat(*environment, WorldNodes::BlurProperty);
				world.Tint = ColorOf(*m_Graph, *environment, "Tint", glm::vec3(1.0f));
				return world;
			}
		}
		// Anything else is baked from the graph; where nothing bakes, its average light is the color
		// (nothing into the Surface: black, as in Blender)
		bool exact = true;
		world.Color = MaterialGraph::EvaluateEmission(m_Solved ? *m_Solved : *m_Graph, nullptr, exact);
		world.Strength = 1.0f;
		return world;
	}

	void World::ApplyIfChanged() {
		if (m_Graph->GetVersion() != m_AppliedVersion) { Apply(); return; }
		if (!WorldDaySky::Get().Active) return;
		// The hour goes on (or its light turned): the sun and the stars every frame, the light of the sky when it is
		// another one. Little steps near the horizon, where it changes the most
		SolveDaySky();
		const glm::vec3 sun = WorldDaySky::Get().State.Sun;
		const float step = glm::mix(0.0015f, 0.006f, glm::smoothstep(0.05f, 0.5f, std::abs(sun.y)));
		if (glm::length(sun - m_BakedSun) > step) PublishSky();
	}

	void World::PublishSky() {
		const Graph::NodeGraph& graph = SolveDaySky();
		m_BakedSun = WorldDaySky::Get().State.Sun;
		m_SkyRuntime->Update(graph);
		const MaterialGraph::CompiledGraph& compiled = m_SkyRuntime->GetCompiled();
		if (!compiled.IsValid()) {
			for (const auto& error : compiled.Errors) LNX_LOG_WARN("World: {0}", error);
			WorldSky::Clear();
			return;
		}
		SkyGraph sky;
		sky.Code = compiled.Code;
		sky.CodeHash = compiled.CodeHash;
		sky.Animated = compiled.UsesTime;
		m_SkyRuntime->GatherData(graph, nullptr, sky.Params, sky.Textures);
		WorldSky::Set(std::move(sky));
	}

	bool World::ReloadImage(const std::string& path) {
		const auto same = [name = std::filesystem::path(path).lexically_normal()](const std::string& other) {
			return !other.empty() && std::filesystem::path(other).lexically_normal() == name;
		};
		bool any = same(Project::ResolveAssetPath(m_CloudMapPath).string()) && LoadCloudMap(true);
		if (const Ref<EnvironmentMap> file = SkyboxRenderer::GetGlobalEnvironment(); file && same(file->GetPath())) {
			file->Reload();
			any = true;
		}
		for (const Ref<Texture2D>& texture : WorldSky::Get().Textures)
			if (texture && same(texture->GetPath())) { PublishSky(); return true; }
		return any;
	}

	void World::Apply() {
		m_AppliedVersion = m_Graph->GetVersion();
		SolveDaySky();
		const WorldDescription world = Evaluate();
		SkyboxRenderer::SetEnabled(m_Enabled);
		WorldVolume::Set(world.Volume);
		const std::optional<CloudParams> clouds = EvaluateClouds();
		WorldClouds::Get().Enabled = clouds.has_value();
		if (clouds) WorldClouds::Get().Params = *clouds;
		LoadCloudMap(false);
		// The compiled graph goes along whenever the file alone does not say the whole sky (tint, blur):
		// renderers that bake prefer it, the others draw the file with its tint and blur
		const bool fileSaysAll = !world.HDRIPath.empty() && world.Tint == glm::vec3(1.0f) && world.Blur <= 0.0f;
		if (fileSaysAll) WorldSky::Clear();
		else PublishSky();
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

	void World::SetInto(const char* input, const char* type, const char* output, bool enabled, float down) {
		Node* existing = FindInto(input, type);
		if (!enabled) {
			if (existing) { m_Graph->RemoveNode(existing->NodeID); m_Graph->Touch(); }
			return;
		}
		if (existing) return;
		Node* world = m_Graph->FindNodeByType(WorldNodes::Output);
		if (!world) world = m_Graph->AddNode(WorldNodes::Output, glm::vec2(300.0f, 0.0f));
		const Graph::ID worldID = world->NodeID;
		Node* node = m_Graph->AddNode(type, world->Position + glm::vec2(-300.0f, down));
		m_Graph->Connect(node->FindOutput(output)->PinID, m_Graph->FindNode(worldID)->FindInput(input)->PinID);
		m_Graph->Touch();
	}

	void World::SetVolumeEnabled(bool enabled) { SetInto("Volume", WorldNodes::Volume, "Volume", enabled, 220.0f); }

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
		m_Graph->Serialize(out, MaterialGraph::StoredProperty);
		out << YAML::EndMap;
	}

	bool World::Deserialize(const YAML::Node& node) {
		if (!node || !node.IsMap()) return false;
		m_Enabled = node["Enabled"].as<bool>(true);
		ResetTime();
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
