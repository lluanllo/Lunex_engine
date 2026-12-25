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
#include "Renderer/RenderOptions.h"
#include "RHI/RHI.h"
#include "Utils/PlatformUtils.h"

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
				Settings::EndSection();
			}
		}
	}

}
