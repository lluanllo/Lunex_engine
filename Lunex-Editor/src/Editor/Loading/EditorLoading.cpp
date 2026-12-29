#include "stpch.h"
#include "EditorLoading.h"

#include "Editor/Scene/SceneSession.h"
#include "Project/ProjectThumbnail.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"
#include "Scene/SceneLoader.h"

#include <algorithm>

namespace Lunex {

	namespace {
		// Of the main thread per frame: the bar still moves, and it does not take much longer than all at once
		constexpr float kSceneMs = 24.0f, kShaderMs = 24.0f;
		constexpr int kSeen = 2;         // frames until what was said is on the screen

		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }
	}

	void EditorLoading::OpenProject(const std::filesystem::path& projectFile, std::function<bool()> open, std::function<float(std::string&)> work) {
		const std::filesystem::path directory = projectFile.parent_path();
		std::string name = directory.filename().string();
		if (name.empty()) name = projectFile.stem().string();
		m_Screen.Start(name, projectFile.string(), true, ProjectThumbnail::GetPath(directory));
		m_OpenProject = std::move(open);
		m_Work = std::move(work);
		if (m_Work) { m_Screen.Show("Copying the project", "", 0.0f); Go(Step::Work); return; }
		m_Screen.Show("Opening the project", "reading its assets", 0.02f);
		Go(Step::Project);
	}

	void EditorLoading::OpenScene(const std::filesystem::path& file, std::function<void(bool)> done) {
		if (!m_Screen.Covers()) m_Screen.Start("Opening " + file.stem().string(), file.string(), false);
		m_Screen.Show("Reading the scene", file.filename().string(), 0.06f);
		m_Done = std::move(done);
		m_Scenes.BeginOpen(file);
		Go(Step::Scene);
	}

	void EditorLoading::Update() {
		if (m_Step == Step::None) return;
		m_Frames++;
		switch (m_Step) {
			case Step::None: break;
			case Step::Work: {
				std::string detail;
				const float progress = m_Work(detail);
				// (the bar never goes back, and opening it comes after)
				m_Screen.Show("Copying the project", detail, 0.5f * progress);
				if (progress < 1.0f) break;
				m_Work = nullptr;
				m_Screen.Show("Opening the project", "reading its assets", 0.5f);
				Go(Step::Project);
				break;
			}
			case Step::Project: {
				if (m_Frames <= kSeen) break;
				const auto open = std::move(m_OpenProject);
				m_OpenProject = nullptr;
				// (it goes on to Step::Scene by asking for the start scene)
				const bool opened = open && open();
				if (m_Step == Step::Project) { if (opened) Go(Step::Renderer); else End(); }
				break;
			}
			case Step::Scene: {
				const SceneLoader::Status status = SceneLoader::Get().GetStatus();
				m_Screen.Show(status.What, status.Detail, 0.06f + 0.64f * std::max(status.Progress, 0.0f));
				const SceneSession::Opening state = m_Scenes.UpdateOpen(kSceneMs);
				if (state == SceneSession::Opening::Busy) break;
				if (m_Done) std::exchange(m_Done, nullptr)(state == SceneSession::Opening::Done);
				if (state == SceneSession::Opening::Failed && !m_Screen.Covers()) { End(); break; }
				if (m_Step == Step::Scene) Go(Step::Renderer);
				break;
			}
			case Step::Renderer:
				m_Screen.Show("Preparing the renderer", "textures, sky and light", 0.72f);
				if (m_Frames <= kSeen) break;
				m_MostShaders = 0;
				if (IsVulkan()) VulkanSceneRenderer::Get().SetCompileBudget(kShaderMs);
				Go(Step::Shaders);
				break;
			case Step::Shaders: {
				if (m_Frames < 2) break;   // (counted by the frame before)
				const uint32_t left = IsVulkan() ? VulkanSceneRenderer::Get().GetStats().ShadersWaiting : 0;
				m_MostShaders = std::max(m_MostShaders, left);
				if (left == 0 && m_Frames > 4) { End(); break; }
				const uint32_t done = m_MostShaders - left;
				m_Screen.Show("Compiling shaders", m_MostShaders ? std::to_string(done) + " of " + std::to_string(m_MostShaders) + " materials" : "",
					0.8f + 0.2f * (m_MostShaders ? static_cast<float>(done) / static_cast<float>(m_MostShaders) : 1.0f));
				break;
			}
		}
	}

	void EditorLoading::End() {
		if (IsVulkan()) VulkanSceneRenderer::Get().SetCompileBudget(-1.0f);
		m_Screen.Finish();
		Go(Step::None);
	}

}
