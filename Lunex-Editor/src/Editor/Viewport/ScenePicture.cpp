#include "stpch.h"
#include "ScenePicture.h"

#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"
#include "Panels/ContentBrowser/AssetFileOperations.h"
#include "Project/Project.h"
#include "Project/ProjectThumbnail.h"
#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <chrono>
#include <ctime>

namespace Lunex {

	namespace {
		struct Choice { const char* Name; glm::ivec2 Size; };
		const Choice kChoices[] = {
			{ "As the viewport", { 0, 0 } }, { "1920 x 1080", { 1920, 1080 } }, { "2560 x 1440", { 2560, 1440 } },
			{ "3840 x 2160 (4K)", { 3840, 2160 } }, { "2048 x 2048", { 2048, 2048 } }, { "1080 x 1920 (upright)", { 1080, 1920 } } };

		std::filesystem::path NewFile() {
			const Ref<Project> project = Project::GetActive();
			if (!project) return {};
			const std::time_t now = std::time(nullptr);
			char name[64];
			std::strftime(name, sizeof(name), "%Y-%m-%d %H.%M.%S.png", std::localtime(&now));
			return project->GetProjectDirectory() / "Pictures" / name;
		}
	}

	void ScenePicture::Take() { Take(NewFile(), kChoices[m_SizeChoice].Size, m_Frames); }

	void ScenePicture::Take(const std::filesystem::path& file, const glm::ivec2& size, int frames) {
		if (IsActive() || file.empty()) return;
		if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) { LNX_LOG_WARN("Take a Picture needs Vulkan (Settings > Render > Graphics API)"); return; }
		m_File = file;
		m_Size = size;
		m_Left = std::clamp(frames, 2, 20000);
	}

	void ScenePicture::AfterRender() {
		if (!IsActive() || --m_Left > 0) return;
		Ref<Texture2D> image = VulkanSceneRenderer::Get().SnapshotOutput(0);
		if (!image) { LNX_LOG_ERROR("The picture could not be taken: there is no image of the view"); return; }
		m_Last = m_File;
		VulkanSceneRenderer::ReadbackWhenReady(image, [file = m_File](std::vector<uint8_t>&& pixels, uint32_t width, uint32_t height) {
			JobSystem::Get().ScheduleIO([file, width, height, pixels = std::move(pixels)] {
				if (ProjectThumbnail::SaveFromPixels(pixels.data(), width, height, file, width)) LNX_LOG_INFO("Picture of {0} x {1}: {2}", width, height, file.string());
				else LNX_LOG_ERROR("The picture could not be written: {0}", file.string());
			});
		});
	}

	void ScenePicture::OnImGuiRender() {
		if (!m_Open) return;
		using namespace UI;
		ImGui::SetNextWindowSize(ImVec2(380.0f, 0.0f), ImGuiCond_FirstUseEver);
		if (BeginPanel("Take a Picture", &m_Open)) {
			std::vector<std::string> names;
			for (const Choice& c : kChoices) names.push_back(c.Name);
			PropertyDropdown("Size", m_SizeChoice, names, "Of the image. The viewport takes its shape while it is made");
			PropertyInt("Frames", m_Frames, 1.0f, 2, 20000, "How many are drawn before the picture. With the path tracer each one adds samples: hundreds give a clean image");
			PropertyCheckbox("Overlays", m_Overlays, "Leave the grid, the icons and the outlines in it");
			ImGui::Spacing();
			ImGui::BeginDisabled(IsActive());
			if (ButtonBlock(IsActive() ? ("Drawing... " + std::to_string(m_Left)).c_str() : "Take It", ButtonVariant::Primary)) Take();
			ImGui::EndDisabled();
			if (!m_Last.empty() && ButtonBlock("Show in Its Folder")) AssetFiles::ShowInExplorer(m_Last, true);
		}
		EndPanel();
	}

}
