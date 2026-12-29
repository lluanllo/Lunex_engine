#include "stpch.h"
#include "RasterSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

namespace Lunex::RasterSections {

	void DrawEffects() {
		using namespace UI;
		
		{
			auto& ppConfig = PostProcessRenderer::GetConfig();
			
			if (!PostProcessRenderer::IsInitialized()) {
				TextColored(Colors::Warning(), "Post-processing not initialized (requires Deferred Rendering)");
				return;
			}
			
			// ========================================
			// BLOOM
			// ========================================
			if (Settings::BeginSection("Bloom")) {
			
			PropertyCheckbox("Enable Bloom", ppConfig.EnableBloom, "Enable bloom post-processing effect");
			
			if (ppConfig.EnableBloom) {
				const char* bloomSources[] = { "Everything bright", "Only lights" };
				PropertyDropdown("Source", ppConfig.BloomSource, bloomSources, 2,
					"Only lights: emissive materials, particles and the sun. Lit white walls do not glow");
				PropertyFloat("Threshold", ppConfig.BloomThreshold, 0.05f, 0.0f, 5.0f,
					"Brightness threshold for bloom extraction (lower = more glow)");
				
				PropertyFloat("Intensity", ppConfig.BloomIntensity, 0.01f, 0.0f, 3.0f,
					"Bloom contribution to the final image");
				
				PropertyFloat("Radius", ppConfig.BloomRadius, 0.1f, 0.1f, 5.0f,
					"Blur kernel spread (higher = wider glow)");
				
				float mipLevelsF = static_cast<float>(ppConfig.BloomMipLevels);
				if (PropertyFloat("Quality (Mip Levels)", mipLevelsF, 1.0f, 1.0f, 8.0f,
					"Number of downsample passes (more = smoother bloom, slightly slower)")) {
					ppConfig.BloomMipLevels = static_cast<int>(mipLevelsF);
				}
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Vignette")) {
			
			PropertyCheckbox("Enable Vignette", ppConfig.EnableVignette, "Enable vignette effect");
			
			if (ppConfig.EnableVignette) {
				PropertySlider("Intensity##Vignette", ppConfig.VignetteIntensity, 0.0f, 1.0f, "%.2f",
					"How much the edges darken");
				
				PropertySlider("Roundness", ppConfig.VignetteRoundness, 0.0f, 2.0f, "%.2f",
					"Shape roundness (1.0 = circular, lower = more rectangular)");
				
				PropertySlider("Smoothness", ppConfig.VignetteSmoothness, 0.01f, 1.0f, "%.2f",
					"Transition smoothness from center to edges");
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Chromatic Aberration")) {
			
			PropertyCheckbox("Enable Chromatic Aberration", ppConfig.EnableChromaticAberration,
				"Enable chromatic aberration effect");
			
			if (ppConfig.EnableChromaticAberration) {
				PropertyFloat("Intensity##ChromAb", ppConfig.ChromaticAberrationIntensity, 0.1f, 0.0f, 20.0f,
					"Amount of color channel separation");
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Emissive Lighting")) {
				PropertyCheckbox("Emissive Materials Light the Scene", ppConfig.EmissiveLighting,
					"Meshes with an emission shader illuminate their surroundings (no Light component needed)");
				if (ppConfig.EmissiveLighting) {
					PropertySlider("Intensity##EmissiveLight", ppConfig.EmissiveLightIntensity, 0.0f, 5.0f, "%.2f",
						"Scale of the light received from emissive meshes");
					PropertyInt("Shadows##EmissiveLight", ppConfig.EmissiveShadows, 0.1f, 0, 16,
						"How many of them cast shadows: the ones that light the view most (Vulkan; long emitters count once per piece)");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Ambient Occlusion")) {
				PropertyCheckbox("Enable AO", ppConfig.EnableAO, "Contact shadows: corners, creases and objects close to each other hide part of the ambient light and of the light of emissive surfaces (Vulkan)");
				if (ppConfig.EnableAO) {
					PropertySlider("Radius##AO", ppConfig.AORadius, 0.05f, 4.0f, "%.2f", "How far around each point surfaces hide its light (world units)");
					PropertySlider("Intensity##AO", ppConfig.AOIntensity, 0.0f, 4.0f, "%.2f", "How dark the occluded parts get");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Contact Shadows")) {
				PropertyCheckbox("Enable Contact Shadows", ppConfig.EnableContactShadows,
					"Small sun shadows the shadow map is too coarse for: objects resting on the floor, creases, small details");
				if (ppConfig.EnableContactShadows) {
					PropertySlider("Strength##ContactShadows", ppConfig.ContactShadowStrength, 0.0f, 1.0f, "%.2f", "How dark they get");
					PropertyCheckbox("Thin Things Are Thin", ppConfig.ContactShadowThin,
						"Leaves, grass and wires cast as wide as they are seen. Off: everything is as thick as Thickness says, darker but with patches around thin things");
					PropertySlider("Length##ContactShadows", ppConfig.ContactShadowLength, 0.02f, 2.0f, "%.2f", "How far towards the sun each point looks for something in front of it (world units)");
					PropertySlider("Thickness##ContactShadows", ppConfig.ContactShadowThickness, 0.01f, 2.0f, "%.2f", "How thick the surfaces the depth buffer shows are taken to be (world units)");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Global Illumination")) {
				PropertyCheckbox("Traced Light Probes", ppConfig.ProbeGI,
					"Light bounced between every surface, and sky light only where the sky is seen, from probes around the camera that the "
					"path tracer lights (ray tracing GPUs). Replaces SSGI");
				if (ppConfig.ProbeGI) {
					PropertySlider("Probe Spacing", ppConfig.ProbeSpacing, 0.25f, 4.0f, "%.2f",
						"World units between probes: closer probes follow small rooms and thin walls better, the grid (32 x 16 x 32) covers less");
					float rays = static_cast<float>(ppConfig.ProbeRays);
					if (PropertySlider("Rays per Probe", rays, 32.0f, 256.0f, "%.0f", "Rays traced from a probe each time it is updated (quality vs. performance)"))
						ppConfig.ProbeRays = static_cast<int>(rays);
					float budget = static_cast<float>(ppConfig.ProbeBudget);
					if (PropertySlider("Probes per Frame", budget, 64.0f, 4096.0f, "%.0f", "Probes updated each frame: how fast the light follows changes"))
						ppConfig.ProbeBudget = static_cast<int>(budget);
					PropertyCheckbox("Traced Caustics", ppConfig.TracedCaustics,
						"Light focused by glass and polished metal, from the path tracer's photons (photons, radius and limit: Path Tracer > Caustics)");
				}
				PropertyCheckbox("Enable SSGI", ppConfig.EnableSSGI, "Screen-space global illumination: light bounces between the visible surfaces");
				if (ppConfig.EnableSSGI) {
					PropertySlider("Intensity##SSGI", ppConfig.SSGIIntensity, 0.0f, 4.0f, "%.2f", "Strength of the bounced light");
					PropertySlider("Radius##SSGI", ppConfig.SSGIRadius, 0.5f, 30.0f, "%.1f", "How far the bounced light reaches (world units)");
					float rays = static_cast<float>(ppConfig.SSGIRays);
					if (PropertySlider("Rays##SSGI", rays, 1.0f, 8.0f, "%.0f", "Rays per pixel and frame (quality vs. performance)")) {
						ppConfig.SSGIRays = static_cast<int>(rays);
					}
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Lens Flare")) {
				PropertyCheckbox("Enable Lens Flare", ppConfig.EnableLensFlare, "Ghosts, halo and streaks of the lights in view");
				if (ppConfig.EnableLensFlare) {
					PropertySlider("Intensity##Flare", ppConfig.LensFlareIntensity, 0.0f, 2.0f, "%.2f", "Strength of the flare");
					float ghosts = static_cast<float>(ppConfig.LensFlareGhosts);
					if (PropertySlider("Ghosts##Flare", ghosts, 0.0f, 12.0f, "%.0f", "Mirrored copies of the lights across the screen center")) {
						ppConfig.LensFlareGhosts = static_cast<int>(ghosts);
					}
					PropertySlider("Halo Radius##Flare", ppConfig.LensFlareHalo, 0.0f, 1.0f, "%.2f", "Radius of the halo ring");
					PropertySlider("Color Fringes##Flare", ppConfig.LensFlareDistortion, 0.0f, 10.0f, "%.1f", "Chromatic separation of ghosts and halo");
					PropertySlider("Streaks##Flare", ppConfig.LensFlareStreaks, 0.0f, 2.0f, "%.2f", "Horizontal anamorphic streaks");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Traced Reflections")) {
				PropertyCheckbox("Enabled##TracedReflections", ppConfig.TracedReflections,
					"Mirrors, metals and glossy floors show what is behind the camera or hidden too, blurred as the surface is rough: rays against "
					"the scene (Vulkan, ray tracing GPUs)");
				if (ppConfig.TracedReflections) {
					PropertySlider("Max Roughness##TracedReflections", ppConfig.TracedReflectionRoughness, 0.05f, 1.0f, "%.2f",
						"Rougher surfaces reflect the light probes or the sky: less is cheaper");
					PropertySlider("Intensity##TracedReflections", ppConfig.TracedReflectionIntensity, 0.0f, 1.0f, "%.2f", "How much of them is seen: less leaves more of the light probes' reflection");
					PropertyCheckbox("A Ray per Pixel", ppConfig.TracedReflectionsFullSize, "Sharper mirrors, about three times the cost: else there is one for every four pixels");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Screen-Space Reflections")) {

			PropertyCheckbox("Enable SSR", ppConfig.EnableSSR, "Enable screen-space reflections");

			if (ppConfig.EnableSSR) {
				PropertySlider("Intensity##SSR", ppConfig.SSRIntensity, 0.0f, 2.0f, "%.2f",
					"Strength of the reflections");
				PropertyFloat("Max Distance##SSR", ppConfig.SSRMaxDistance, 0.5f, 1.0f, 200.0f,
					"Maximum ray length in world units");
				PropertySlider("Thickness##SSR", ppConfig.SSRThickness, 0.01f, 5.0f, "%.2f",
					"Depth tolerance for a ray hit (higher = fewer gaps, more false hits)");
				float steps = static_cast<float>(ppConfig.SSRMaxSteps);
				if (PropertySlider("Steps##SSR", steps, 8.0f, 256.0f, "%.0f",
					"Ray march steps (quality vs. performance)")) {
					ppConfig.SSRMaxSteps = static_cast<int>(steps);
				}
				PropertySlider("Max Roughness##SSR", ppConfig.SSRMaxRoughness, 0.05f, 1.0f, "%.2f",
					"Surfaces rougher than this receive no SSR");
			}
				Settings::EndSection();
			}
		}
	}

}
