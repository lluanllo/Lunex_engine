#include "stpch.h"
#include "SceneSettingsSerializer.h"
#include "YamlFields.h"

#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Shadows/ShadowSystem.h"

namespace Lunex::SceneSettingsSerializer {

	namespace {
		using YamlFields::ReadInto;
		constexpr const char* kShadows = "GlobalShadows";

		void WriteSkybox(YAML::Emitter& out) {
			out << YAML::Key << "GlobalSkybox" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << SkyboxRenderer::IsEnabled();
			if (SkyboxRenderer::HasEnvironmentLoaded()) {
				const std::string hdri = SkyboxRenderer::GetHDRIPath();
				if (!hdri.empty()) {
					out << YAML::Key << "HDRIPath" << YAML::Value << hdri;
					out << YAML::Key << "Intensity" << YAML::Value << SkyboxRenderer::GetIntensity();
					out << YAML::Key << "Rotation" << YAML::Value << SkyboxRenderer::GetRotation();
					out << YAML::Key << "Tint" << YAML::Value << SkyboxRenderer::GetTint();
					out << YAML::Key << "Blur" << YAML::Value << SkyboxRenderer::GetBlur();
				}
			}
			else {
				// Without an HDRI the sky is a colour
				out << YAML::Key << "HDRIPath" << YAML::Value << "";
				out << YAML::Key << "BackgroundColor" << YAML::Value << SkyboxRenderer::GetBackgroundColor();
			}
			out << YAML::EndMap;
		}

		void ReadSkybox(const YAML::Node& sky) {
			if (!sky) {
				SkyboxRenderer::SetEnabled(false);
				LNX_LOG_INFO("No global skybox data found, using defaults");
				return;
			}
			ReadInto<bool>(sky, "Enabled", [](bool v) { SkyboxRenderer::SetEnabled(v); });
			if (!sky["HDRIPath"]) return;

			const std::string hdri = sky["HDRIPath"].as<std::string>();
			if (hdri.empty()) {
				ReadInto<glm::vec3>(sky, "BackgroundColor", [](const glm::vec3& v) { SkyboxRenderer::SetBackgroundColor(v); });
				return;
			}
			if (!SkyboxRenderer::LoadHDRI(hdri)) { LNX_LOG_WARN("Failed to load HDRI from: {0}", hdri); return; }
			ReadInto<float>(sky, "Intensity", [](float v) { SkyboxRenderer::SetIntensity(v); });
			ReadInto<float>(sky, "Rotation", [](float v) { SkyboxRenderer::SetRotation(v); });
			ReadInto<glm::vec3>(sky, "Tint", [](const glm::vec3& v) { SkyboxRenderer::SetTint(v); });
			ReadInto<float>(sky, "Blur", [](float v) { SkyboxRenderer::SetBlur(v); });
			LNX_LOG_INFO("Loaded global HDRI: {0}", hdri);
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
			shadows.SetConfig(c);
			LNX_LOG_INFO("Loaded global shadow settings (Enabled={0}, CSM={1}x{2}, MaxDist={3})",
				shadows.IsEnabled() ? "true" : "false", c.CSMCascadeCount, c.DirectionalResolution, c.MaxShadowDistance);
		}
#undef LNX_SHADOW_CONFIG_FIELDS
	}

	void Write(YAML::Emitter& out) {
		WriteSkybox(out);
		WriteShadows(out);
	}

	void Read(const YAML::Node& scene) {
		ReadSkybox(scene["GlobalSkybox"]);
		ReadShadows(scene["GlobalShadows"]);
	}

}
