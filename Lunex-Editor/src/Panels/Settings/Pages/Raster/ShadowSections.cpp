#include "stpch.h"
#include "RasterSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/Shadows/ShadowSystem.h"
#include "RHI/RHI.h"
#include "Scene/Lighting/LightSystem.h"

namespace Lunex::RasterSections {

	void DrawShadows() {
		using namespace UI;
		
		{
			auto& shadowSystem = ShadowSystem::Get();
			ShadowConfig config = shadowSystem.GetConfig();
			bool configChanged = false;
			// Vulkan fits its own bias and filters every shadow as wide as the sun or the light: those options are only shown where they work
			const bool openGL = RHI::GetCurrentAPI() == RHI::GraphicsAPI::OpenGL;
			const char* resOptions[] = { "512", "1024", "2048", "4096" };
			int resValues[] = { 512, 1024, 2048, 4096 };
			if (Settings::BeginSection("Shadows", true)) {
			
			// ========================================
			// GLOBAL SHADOW SETTINGS
			// ========================================
			bool shadowsEnabled = shadowSystem.IsEnabled();
			if (PropertyCheckbox("Enable Shadows", shadowsEnabled)) {
				shadowSystem.SetEnabled(shadowsEnabled);
			}
			
			if (!shadowsEnabled) {
				TextWrapped("Shadows are disabled globally.", TextVariant::Muted);
				Settings::EndSection();
				return;
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Directional Light (CSM)")) {
			
			bool hasSunLight = LightSystem::Get().HasSunLight();
			if (hasSunLight) {
				TextColored(Colors::Success(), "Sun Light detected ~ CSM active");
			} else {
				uint32_t dirCount = LightSystem::Get().GetDirectionalLightCount();
				if (dirCount > 0) {
					TextColored(Colors::Info(), "%d Directional Light(s) ~ CSM active", dirCount);
				} else {
					TextColored(Colors::TextMuted(), "No directional lights in scene");
				}
			}
			
			AddSpacing(SpacingValues::XS);
			
			// CSM Resolution
			int dirRes = static_cast<int>(config.DirectionalResolution);
			int resIdx = 2; // default 2048
			for (int i = 0; i < 4; i++) {
				if (resValues[i] == dirRes) { resIdx = i; break; }
			}
			if (PropertyDropdown("Resolution", resIdx, resOptions, 4, "Shadow map resolution per cascade")) {
				config.DirectionalResolution = resValues[resIdx];
				configChanged = true;
			}
			
			// Cascade count
			const char* cascadeOptions[] = { "1", "2", "3", "4", "5", "6" };
			const int maxCascades = openGL ? 6 : 4;
			int cascadeIdx = static_cast<int>(config.CSMCascadeCount) - 1;
			cascadeIdx = glm::clamp(cascadeIdx, 0, maxCascades - 1);
			if (PropertyDropdown("Cascade Count", cascadeIdx, cascadeOptions, maxCascades, "Number of shadow cascades (1-6, on Vulkan 1-4)")) {
				config.CSMCascadeCount = static_cast<uint32_t>(cascadeIdx + 1);
				configChanged = true;
			}
			
			// Max shadow distance
			if (PropertyFloat("Max Distance", config.MaxShadowDistance, 1.0f, 10.0f, 1000.0f, "Maximum distance for directional shadows")) {
				configChanged = true;
			}
			
			// Split lambda
			if (PropertySlider("Split Lambda", config.CSMSplitLambda, 0.0f, 1.0f, "%.2f", "0 = linear splits, 1 = logarithmic splits")) {
				configChanged = true;
			}
			
			// Directional bias
			if (openGL && PropertyFloat("Bias", config.DirectionalBias, 0.0001f, 0.0f, 0.05f, "Depth bias for directional shadows")) {
				configChanged = true;
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Spot & Point Light Shadows")) {
			
			uint32_t spotCount = LightSystem::Get().GetSpotLightCount();
			uint32_t pointCount = LightSystem::Get().GetPointLightCount();
			Text("  Spot Lights: %d  |  Point Lights: %d", spotCount, pointCount);
			
			AddSpacing(SpacingValues::XS);
			
			// Spot resolution
			int spotRes = static_cast<int>(config.SpotResolution);
			int spotResIdx = 1; // default 1024
			for (int i = 0; i < 4; i++) {
				if (resValues[i] == spotRes) { spotResIdx = i; break; }
			}
			if (PropertyDropdown(openGL ? "Spot Resolution" : "Resolution##Local", spotResIdx, resOptions, 4, openGL ? "Shadow map resolution for spot lights"
				: "Largest shadow map of a spot light or a side of a point light: it is halved until every light in view fits")) {
				config.SpotResolution = resValues[spotResIdx];
				configChanged = true;
			}
			
			// Point resolution
			int pointRes = static_cast<int>(config.PointResolution);
			int pointResIdx = 0; // default 512
			for (int i = 0; i < 4; i++) {
				if (resValues[i] == pointRes) { pointResIdx = i; break; }
			}
			if (openGL && PropertyDropdown("Point Resolution", pointResIdx, resOptions, 4, "Shadow map resolution per cubemap face")) {
				config.PointResolution = resValues[pointResIdx];
				configChanged = true;
			}
			
			// Spot bias
			if (openGL && PropertyFloat("Spot Bias", config.SpotBias, 0.0001f, 0.0f, 0.1f, "Depth bias for spot light shadows")) {
				configChanged = true;
			}
			
			// Point bias
			if (openGL && PropertyFloat("Point Bias", config.PointBias, 0.001f, 0.0f, 0.5f, "Depth bias for point light shadows")) {
                configChanged = true;
            }
				Settings::EndSection();
			}
			if (openGL && Settings::BeginSection("Filtering & Softening")) {
			
			// Filter mode (hard shadows for e.g. space games)
			const char* filterOptions[] = { "Hard", "Soft", "Physical" };
			if (PropertyDropdown("Filter", config.FilterMode, filterOptions, 3,
				"Hard: crisp edges (single filtered tap). Soft: penumbra of constant world size. Physical: penumbrae as wide as the sun's disc makes them (sharp at contact, softer far from what casts them)")) {
				configChanged = true;
			}
			if (config.FilterMode == 1) {
				if (PropertySlider("Softness", config.Softness, 0.005f, 0.5f, "%.3f",
					"Penumbra radius in world units (same on every cascade)")) {
					configChanged = true;
				}
			}

			float interval = static_cast<float>(config.FarCascadeUpdateInterval);
			if (PropertySlider("Far Cascade Update", interval, 1.0f, 8.0f, "every %.0f frames",
				"Cascades 3+ are re-rendered every N frames (performance)")) {
				config.FarCascadeUpdateInterval = static_cast<uint32_t>(interval);
				configChanged = true;
			}

			// PCF Radius (spot / point lights)
			if (PropertyFloat("PCF Radius", config.PCFRadius, 0.1f, 0.0f, 8.0f, "Filter radius (texels) for spot and point light shadows")) {
				configChanged = true;
			}
			
			// Distance-based softening
			if (PropertyFloat("Soften Start Dist", config.DistanceSofteningStart, 1.0f, 0.0f, 500.0f,
				"Distance from camera where shadows begin to soften")) {
				configChanged = true;
			}
			
			if (PropertyFloat("Soften Max", config.DistanceSofteningMax, 0.1f, 1.0f, 10.0f,
				"Maximum PCF radius multiplier at far distance")) {
				configChanged = true;
			}
				Settings::EndSection();
			}
			if (openGL && Settings::BeginSection("Shadow Color Tinting")) {
			
			if (PropertyCheckbox("Enable Sky Tint", config.EnableSkyColorTint, "Tint shadows with sky/environment color")) {
				configChanged = true;
			}
			
			if (config.EnableSkyColorTint) {
				if (PropertySlider("Tint Strength", config.SkyTintStrength, 0.0f, 0.5f, "%.2f",
					"How much sky color bleeds into shadowed areas")) {
					configChanged = true;
				}
			}
				Settings::EndSection();
			}
			if (openGL && Settings::BeginSection("Shadow Statistics")) {
			
			auto stats = shadowSystem.GetStatistics();
			TextColored(Colors::TextSecondary(), "  Maps Rendered: %d", stats.ShadowMapsRendered);
			TextColored(Colors::TextSecondary(), "  Cascades: %d", stats.CascadesRendered);
			TextColored(Colors::TextSecondary(), "  Spot Maps: %d", stats.SpotMapsRendered);
			TextColored(Colors::TextSecondary(), "  Point Faces: %d", stats.PointFacesRendered);
			TextColored(Colors::TextSecondary(), "  Draw Calls: %d", stats.ShadowDrawCalls);
				Settings::EndSection();
			}

			// Apply config changes
			if (configChanged) {
				shadowSystem.SetConfig(config);
			}
		}
	}

}
