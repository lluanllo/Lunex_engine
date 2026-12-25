#include "stpch.h"
#include "SceneSettingsSerializer.h"
#include "YamlFields.h"

#include "Scene/World/World.h"
#include "Renderer/Shadows/ShadowSystem.h"

namespace Lunex::SceneSettingsSerializer {

	namespace {
		using YamlFields::ReadInto;
		constexpr const char* kShadows = "GlobalShadows";
		constexpr int kShadowsVersion = 2;

		// Scenes saved before the World graph: their sky settings become a graph
		void ReadLegacySkybox(const YAML::Node& sky) {
			if (!sky) {
				World::Get().FromSkyboxSettings(false, "", glm::vec3(0.05f), 1.0f, 0.0f, glm::vec3(1.0f), 0.0f);
				LNX_LOG_INFO("No world in the scene: a default one");
				return;
			}
			const bool enabled = sky["Enabled"].as<bool>(true);
			const std::string hdri = sky["HDRIPath"] ? sky["HDRIPath"].as<std::string>() : std::string();
			glm::vec3 color(0.05f), tint(1.0f);
			float intensity = 1.0f, rotation = 0.0f, blur = 0.0f;
			ReadInto<glm::vec3>(sky, "BackgroundColor", [&](const glm::vec3& v) { color = v; });
			ReadInto<float>(sky, "Intensity", [&](float v) { intensity = v; });
			ReadInto<float>(sky, "Rotation", [&](float v) { rotation = v; });
			ReadInto<glm::vec3>(sky, "Tint", [&](const glm::vec3& v) { tint = v; });
			ReadInto<float>(sky, "Blur", [&](float v) { blur = v; });
			World::Get().FromSkyboxSettings(enabled, hdri, color, intensity, rotation, tint, blur);
			LNX_LOG_INFO("World made from the old sky settings{0}", hdri.empty() ? "" : " (HDRI " + hdri + ")");
		}

		// Every field of the shadow configuration, written and read the same way
#define LNX_SHADOW_CONFIG_FIELDS(X) \
		X(DirectionalResolution) X(CSMCascadeCount) X(CSMSplitLambda) X(MaxShadowDistance) X(DirectionalBias) \
		X(SpotResolution) X(PointResolution) X(SpotBias) X(PointBias) \
		X(EnablePCF) X(PCFRadius) X(FilterMode) X(Softness) X(FarCascadeUpdateInterval) \
		X(DistanceSofteningStart) X(DistanceSofteningMax) \
		X(EnableSkyColorTint) X(SkyTintStrength)

		void WriteShadows(YAML::Emitter& out) {
			auto& shadows = ShadowSystem::Get();
			const ShadowConfig& c = shadows.GetConfig();
			out << YAML::Key << kShadows << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Version" << YAML::Value << kShadowsVersion;
			out << YAML::Key << "Enabled" << YAML::Value << shadows.IsEnabled();
			LNX_SHADOW_CONFIG_FIELDS(LNX_YAML_WRITE_FIELD)
			out << YAML::EndMap;
		}

		void ReadShadows(const YAML::Node& node) {
			if (!node) { LNX_LOG_INFO("No global shadow data found, using defaults"); return; }
			auto& shadows = ShadowSystem::Get();
			ReadInto<bool>(node, "Enabled", [&](bool v) { shadows.SetEnabled(v); });
			ShadowConfig c = shadows.GetConfig();
			constexpr const char* kName = kShadows;
			LNX_SHADOW_CONFIG_FIELDS(LNX_YAML_READ_FIELD)
			// Vulkan drew 100 m whatever the scene said, and 200 was the default nobody had touched: scenes look as they did there
			if (!node["Version"] && c.MaxShadowDistance == 200.0f) c.MaxShadowDistance = ShadowConfig{}.MaxShadowDistance;
			shadows.SetConfig(c);
			LNX_LOG_INFO("Loaded global shadow settings (Enabled={0}, CSM={1}x{2}, MaxDist={3})",
				shadows.IsEnabled() ? "true" : "false", c.CSMCascadeCount, c.DirectionalResolution, c.MaxShadowDistance);
		}
#undef LNX_SHADOW_CONFIG_FIELDS
	}

	void Write(YAML::Emitter& out) {
		out << YAML::Key << "World" << YAML::Value;
		World::Get().Serialize(out);
		WriteShadows(out);
	}

	void Read(const YAML::Node& scene) {
		if (!World::Get().Deserialize(scene["World"])) ReadLegacySkybox(scene["GlobalSkybox"]);
		ReadShadows(scene["GlobalShadows"]);
	}

}
