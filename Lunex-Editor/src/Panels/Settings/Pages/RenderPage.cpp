#include "stpch.h"
#include "RenderPage.h"
#include "Render/RenderSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Core/Application.h"
#include "Project/ProjectManager.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/PostProcess/PostProcessZones.h"
#include "UI/Controls/PostProcessValueUI.h"
#include "UI/Icons/Icons.h"
#include "Renderer/Quality.h"
#include "Renderer/RenderOptions.h"
#include "RHI/RHI.h"
#include "Utils/PlatformUtils.h"

#include <algorithm>

namespace Lunex {

	void RenderPage::Draw(const SettingsContext& context) {
		using namespace UI;

		// Render engine sits above the panels, like Blender
		{
			const auto& pipelines = RenderPipelineRegistry::GetAll();
			std::vector<std::string> names;
			int current = 0;
			for (size_t i = 0; i < pipelines.size(); i++) {
				names.push_back(std::string(pipelines[i]->GetName()) + (pipelines[i]->IsAvailable() ? "" : "  (not available)"));
				if (pipelines[i]->GetType() == RenderPipelineRegistry::GetRequested()) current = static_cast<int>(i);
			}
			if (PropertyDropdown("Render Engine", current, names, "Which renderer draws the viewport and the game")) {
				RenderEngineType type = pipelines[current]->GetType();
				RenderPipelineRegistry::SetRequested(type);
				if (auto project = ProjectManager::GetActiveProject())
					project->GetConfig().RenderEngine = RenderEngineToString(type);
			}
			IRenderPipeline* requested = pipelines[current];
			if (!requested->IsAvailable())
				TextWrapped((requested->GetUnavailableReason() + " Rendering with " + std::string(RenderPipelineRegistry::GetActive()->GetName()) + ".").c_str(), TextVariant::Muted);
			AddSpacing(SpacingValues::SM);

			// Graphics API: the window and every GPU resource depend on it, so the editor relaunches
			// itself on the other API and restores the open scene, camera and selection
			{
				static const std::vector<std::string> apis = { "OpenGL 4.6", "Vulkan 1.3" };
				int api = RHI::GetPreferredAPI() == RHI::GraphicsAPI::Vulkan ? 1 : 0;
				if (PropertyDropdown("Graphics API", api, apis, "Backend used to talk to the GPU. Switching keeps the open scene (unsaved changes are asked about), camera and selection.")) {
					const RHI::GraphicsAPI picked = api == 1 ? RHI::GraphicsAPI::Vulkan : RHI::GraphicsAPI::OpenGL;
					RHI::SetPreferredAPI(picked);
					if (picked != RHI::GetCurrentAPI() && context.OnGraphicsAPISwitch) context.OnGraphicsAPISwitch(api == 1);
				}
				const RHI::GraphicsAPI running = RHI::GetCurrentAPI();
				TextWrapped((std::string("Running on ") + RHI::GraphicsAPIName(running) + " - " +
					(RHI::RHIDevice::Get() ? RHI::RHIDevice::Get()->GetDeviceName() : std::string("?"))).c_str(), TextVariant::Muted);
				if (RHI::GetPreferredAPI() != running) {
					if (ImGui::Button("Switch now")) {
						if (context.OnGraphicsAPISwitch) context.OnGraphicsAPISwitch(RHI::GetPreferredAPI() == RHI::GraphicsAPI::Vulkan);
						else {
							std::vector<std::string> args;
							if (auto project = ProjectManager::GetActiveProject()) args.push_back(project->GetProjectPath().string());
							if (RestartApplication(args)) Application::Get().Close();
						}
					}
				}
				AddSpacing(SpacingValues::SM);
			}
		}

		if (Settings::BeginSection("Quality")) {
			QualityConfig& quality = Quality::Get();
			std::vector<std::string> levels(std::begin(Quality::kLevelNames), std::end(Quality::kLevelNames));
			const auto found = std::find(levels.begin(), levels.end(), Quality::LevelName(quality));
			int level = static_cast<int>(found - levels.begin());
			if (found == levels.end()) levels.push_back(Quality::kCustom);
			if (PropertyDropdown("Level", level, levels, "How much of what the scene asks for is drawn, to try it as a smaller or a bigger card would. The options of the scene and "
				"of the project stay as they are: a level only multiplies them. Saved with the project; a build profile (Quality.Level = Low) or the game's own menu can choose another") &&
				level < Quality::kLevels) quality = Quality::Level(level);
			PropertySlider("Shadow Resolution", quality.ShadowResolution, 0.25f, 2.0f, "x %.2f", "Size of the shadow maps");
			PropertySlider("Shadow Distance", quality.ShadowDistance, 0.25f, 3.0f, "x %.2f", "How far the shadows of the sun reach");
			PropertySlider("Volume Steps", quality.VolumeSteps, 0.2f, 3.0f, "x %.2f", "Slices of the fog along the view (rasterizer on Vulkan)");
			PropertySlider("Light Probes", quality.LightProbes, 0.1f, 4.0f, "x %.2f", "Rays and updates per frame of the traced light probes (rasterizer on Vulkan)");
			PropertySlider("Effect Samples", quality.EffectSamples, 0.25f, 3.0f, "x %.2f", "Screen space reflections and bounced light, motion blur and light shafts");
			PropertySlider("Traced Resolution", quality.TracedResolution, 0.25f, 1.0f, "x %.2f", "Resolution of the path traced image (with DLSS ray reconstruction, a mode of less resolution when this asks for it)");
			PropertySlider("Raster Resolution", quality.RasterResolution, 0.25f, 1.0f, "x %.2f", "Resolution of the rasterized image when Anti-Aliasing is DLSS or the Lunex upscaler: a mode of less resolution when this asks for it");
			PropertySlider("Mesh Detail", quality.Detail, 0.0f, 4.0f, "x %.2f", "Levels of detail of the meshes far away (rasterizer on Vulkan): 1 swaps them when the difference is under a pixel, more is finer, 0 always draws them whole");
			PropertyCheckbox("Virtual Geometry", RenderOptions::Get().VirtualGeometry,
				"Meshes of thousands of triangles are drawn by groups, each with the triangles its size on screen needs, and those hidden are left out (rasterizer on Vulkan). "
				"Off: one level of detail for the whole mesh. The view \"Triangle groups\" shows them. Saved with the project");
			PropertyCheckbox("Voxel Foliage", RenderOptions::Get().VoxelFoliage,
				"The leaves and twigs of the plants made in Nature turn into voxels from afar: they keep the volume of the crown and cost less (rasterizer on Vulkan). "
				"Off: fewer and larger leaves. Saved with the project");
			PropertySlider("Gas Resolution", quality.GasResolution, 0.3f, 1.5f, "x %.2f", "Voxels of fires, smokes and explosions along a side (Vulkan): half of them cost an eighth");
			bool vsync = Application::Get().GetWindow().IsVSync();
			if (PropertyCheckbox("VSync", vsync, "Enable vertical synchronization"))
				Application::Get().GetWindow().SetVSync(vsync);
			Settings::EndSection();
		}

		if (Settings::BeginSection("Performance", false)) {
			PropertyCheckbox("Parallel Draw Collection", RenderOptions::Get().ParallelDrawCollection,
				"Compute mesh world transforms on the job workers (scenes with 64+ meshes). GL submission stays on the main thread.");
			bool culling = DeferredRenderer::IsFrustumCullingEnabled();
			if (PropertyCheckbox("Frustum Culling", culling, "Skip submeshes outside the camera view"))
				DeferredRenderer::SetFrustumCullingEnabled(culling);
			PropertyCheckbox("Texture Streaming", RenderOptions::Get().TextureStreaming,
				"When the video memory runs out, textures that are far away or hidden are kept smaller, and come back when they are needed (Vulkan). A scene that fits is never touched.");
			if (RenderOptions::Get().TextureStreaming)
				PropertySlider("Video Memory Limit", RenderOptions::Get().VideoMemoryLimit, 0.3f, 1.0f, "%.2f", "How much of the video memory the system gives may be taken before textures start to shrink");
			Settings::EndSection();
		}

		RenderSections::DrawAntiAliasing();
		RenderSections::DrawCameraEffects();

		{
			auto& ppConfig = PostProcessRenderer::GetConfig();
			if (Settings::BeginSection("Color Management")) {
				const char* toneMapOptions[] = { "ACES Film", "Reinhard", "Uncharted 2", "None (Linear)" };
				PropertyDropdown("Operator", ppConfig.ToneMapOperator, toneMapOptions, 4, "Tone mapping algorithm");
				PropertyFloat("Exposure##PP", ppConfig.Exposure, 0.01f, 0.01f, 10.0f, "Exposure multiplier before tone mapping");
				PropertyFloat("Gamma", ppConfig.Gamma, 0.01f, 1.0f, 3.0f, "Gamma correction value (2.2 = standard sRGB)");
				PropertyCheckbox("Eye Adaptation", ppConfig.EnableEyeAdaptation, "The exposure follows how bright the image is, a while after it changes: out of a dark place everything dazzles until the eye gets used to it");
				if (ppConfig.EnableEyeAdaptation) {
					PropertySlider("Adaptation Amount", ppConfig.EyeAmount, 0.0f, 1.0f, "%.2f", "How much of the difference is made up for: with 1, day and night end up equally bright");
					PropertySlider("Stops in the Dark", ppConfig.EyeDarkStops, 0.0f, 8.0f, "%.1f", "The most the eye opens in a dark place (each stop doubles the light)");
					PropertySlider("Stops in the Light", ppConfig.EyeBrightStops, 0.0f, 8.0f, "%.1f", "The most the eye closes in a bright place");
					PropertySlider("Speed to the Light", ppConfig.EyeSpeedToLight, 0.1f, 10.0f, "%.1f", "How fast the dazzle goes away");
					PropertySlider("Speed to the Dark", ppConfig.EyeSpeedToDark, 0.1f, 10.0f, "%.1f", "How fast it starts to see in a dark place");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Color Grading", false)) {
				TextWrapped("Of all the project. A place can have its own: + Create > Post Process.", TextVariant::Muted);
				const PostProcessConfig usual;
				for (const PostProcessField& f : PostProcessZones::Fields()) {
					if (std::string_view(f.Group) != "Color" || f.Kind == PostProcessField::Type::ToneMapper || std::string_view(f.Name) == "Gamma") continue;   // (above)
					ImGui::PushID(f.Name);
					glm::vec3 value = f.Read(ppConfig);
					BeginPropertyRow(f.Label, f.Help);
					ImGui::BeginDisabled(value == f.Read(usual));
					if (RemoveButton("As it was")) f.Write(ppConfig, f.Read(usual));
					ImGui::EndDisabled();
					ImGui::SameLine(0.0f, 4.0f);
					if (PostProcessValue(f, value)) f.Write(ppConfig, value);
					EndPropertyRow();
					ImGui::PopID();
				}
				Settings::EndSection();
			}
		}
	}

}
