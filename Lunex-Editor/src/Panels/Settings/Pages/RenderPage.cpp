#include "stpch.h"
#include "RenderPage.h"
#include "Render/RenderSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Core/Application.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/PostProcess/PostProcessZones.h"
#include "UI/Controls/PostProcessValueUI.h"
#include "UI/Icons/Icons.h"
#include "Renderer/Quality.h"
#include "Renderer/RenderOptions.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Viewport/ViewportSettings.h"
#include "RHI/RHI.h"
#include "Utils/PlatformUtils.h"

#include <algorithm>

namespace Lunex {

	namespace {
		// The groups and voxels kept by GpuMeshCache; `remove`: they are deleted
		uintmax_t GeometryCache(bool remove) {
			const auto project = ProjectManager::GetActiveProject();
			if (!project) return 0;
			std::error_code ec;
			std::vector<std::filesystem::path> files;
			uintmax_t bytes = 0;
			for (std::filesystem::directory_iterator it(Project::GetActiveProjectDirectory() / "Cache" / "Geometry", ec), end; !ec && it != end; it.increment(ec)) {
				if (it->path().extension() != ".lcl") continue;
				const uintmax_t size = it->file_size(ec);
				if (!ec) bytes += size;
				files.push_back(it->path());
			}
			if (remove) for (const auto& file : files) std::filesystem::remove(file, ec);
			return bytes;
		}

		void DrawVirtualGeometry(const SettingsContext& context) {
			using namespace UI;
			// (measured every few seconds, not every frame)
			static double s_Measured = -1e9;
			static uintmax_t s_CacheBytes = 0;
			if (!Settings::BeginSection("Virtual Geometry")) return;
			if (ImGui::GetTime() - s_Measured > 5.0) { s_CacheBytes = GeometryCache(false); s_Measured = ImGui::GetTime(); }

			RenderOptions& options = RenderOptions::Get();
			const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
			if (!vulkan) TextWrapped("Only the Vulkan rasterizer draws with these.", TextVariant::Muted);

			const struct { const char* Name; float Detail, Voxel, Shadow, Foliage; } presets[] = {
				{ "Performance", 2.0f, 1.25f, 3.0f, 8.0f }, { "Balanced", 1.0f, 1.0f, 1.5f, 4.0f }, { "Quality", 0.5f, 0.7f, 1.0f, 2.0f } };
			std::vector<std::string> names;
			int preset = 3;
			for (int i = 0; i < 3; i++) {
				names.push_back(presets[i].Name);
				if (options.ClusterError == presets[i].Detail && options.VoxelError == presets[i].Voxel && options.ShadowError == presets[i].Shadow && options.FoliageShadowError == presets[i].Foliage) preset = i;
			}
			if (preset == 3) names.push_back("Custom");
			if (PropertyDropdown("Preset", preset, names, "Sets the four errors below. Performance draws less, Quality draws closer to the real surface") && preset < 3) {
				options.ClusterError = presets[preset].Detail; options.VoxelError = presets[preset].Voxel;
				options.ShadowError = presets[preset].Shadow; options.FoliageShadowError = presets[preset].Foliage;
			}

			PropertyCheckbox("Virtual Geometry", options.VirtualGeometry,
				"Meshes of thousands of triangles are drawn by groups, each with the triangles its size on screen needs. "
				"Off: one level of detail for the whole mesh. The view \"Triangle groups\" shows them");
			ImGui::BeginDisabled(!options.VirtualGeometry);
			PropertySlider("Detail", options.ClusterError, 0.25f, 8.0f, "%.2f px",
				"Pixels a triangle group may be away from the real surface: less is finer and costs more. Multiplied by the one of Quality > Mesh Detail (where 0 turns the groups off)");
			PropertyCheckbox("Occlusion Culling", options.ClusterOcclusion, "Groups and voxels hidden behind something are not drawn. Off: only what is out of view is left out");
			{
				std::vector<int> counts = { 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
				if (std::find(counts.begin(), counts.end(), options.ClusterMinTriangles) == counts.end())
					counts.insert(std::upper_bound(counts.begin(), counts.end(), options.ClusterMinTriangles), options.ClusterMinTriangles);
				std::vector<std::string> names;
				for (int count : counts) names.push_back(std::to_string(count));
				int at = static_cast<int>(std::find(counts.begin(), counts.end(), options.ClusterMinTriangles) - counts.begin());
				if (PropertyDropdown("From Triangles", at, names, "Meshes with at least this many triangles get groups. Changing it uploads every mesh again"))
					options.ClusterMinTriangles = counts[at];
			}
			PropertySlider("Shadow Error", options.ShadowError, 0.5f, 16.0f, "%.1f texels", "Texels of the shadow map a group may be away from the real surface: more makes cheaper shadows");
			ImGui::EndDisabled();

			PropertyCheckbox("Voxel Foliage", options.VoxelFoliage,
				"The leaves and twigs of the plants made in Nature turn into voxels from afar: they keep the volume of the crown and cost less. Off: fewer and larger leaves");
			ImGui::BeginDisabled(!options.VoxelFoliage);
			PropertySlider("Voxel Size", options.VoxelError, 0.5f, 4.0f, "%.2f px",
				"Pixels of error allowed to those plants, wood and voxels alike: more turns them into voxels sooner, and into bigger ones, which is cheaper");
			PropertySlider("Foliage Shadow Error", options.FoliageShadowError, 0.5f, 16.0f, "%.1f texels", "The same as Shadow Error, for plants with voxels");
			ImGui::EndDisabled();

			PropertyCheckbox("Path Tracer Wind", options.TracedWind, "The plants move with the wind in the path traced image too");
			ImGui::BeginDisabled(!options.TracedWind);
			PropertySlider("Wind Budget", options.TracedWindBudget, 0.0f, 20.0f, "%.1f M triangles", "The most triangles the path tracer bends for the wind in a frame (millions)");
			ImGui::EndDisabled();

			if (context.Viewport) {
				BeginPropertyRow("Show", "What the viewport draws");
				if (ImGui::Button("Rendered")) context.Viewport->Shading = ViewportShading::Rendered;
				ImGui::SameLine(0.0f, 4.0f);
				ImGui::BeginDisabled(!vulkan);
				if (ImGui::Button("Triangle Groups")) context.Viewport->Shading = ViewportShading::TriangleGroups;
				ImGui::EndDisabled();
				EndPropertyRow();
			}

			if (vulkan) {
				const auto& stats = VulkanSceneRenderer::Get().GetStats();
				const auto number = [](const char* label, uint32_t value, const char* tooltip) {
					BeginPropertyRow(label, tooltip);
					ImGui::AlignTextToFramePadding();
					ImGui::Text("%u", value);
					EndPropertyRow();
				};
				number("Triangles Drawn", stats.Triangles, "By the camera of the editor view, all meshes");
				number("Groups Drawn", stats.Clusters, "Groups of triangles and bricks of voxels the camera draws (a few frames ago)");
				number("Meshes with Groups", stats.ClusteredMeshes, "Different meshes that are drawn by groups");
			}

			BeginPropertyRow("Cache", "Groups and voxels that took long to make, kept in <project>/Cache/Geometry");
			ImGui::AlignTextToFramePadding();
			ImGui::Text("%.1f MB", static_cast<double>(s_CacheBytes) / (1024.0 * 1024.0));
			ImGui::SameLine();
			if (ImGui::Button("Clear Cache")) { GeometryCache(true); s_CacheBytes = GeometryCache(false); }
			EndPropertyRow();
			Settings::EndSection();
		}
	}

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
			PropertySlider("Gas Resolution", quality.GasResolution, 0.3f, 1.5f, "x %.2f", "Voxels of fires, smokes and explosions along a side (Vulkan): half of them cost an eighth");
			bool vsync = Application::Get().GetWindow().IsVSync();
			if (PropertyCheckbox("VSync", vsync, "Enable vertical synchronization"))
				Application::Get().GetWindow().SetVSync(vsync);
			Settings::EndSection();
		}

		DrawVirtualGeometry(context);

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
