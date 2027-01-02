#include "EditorLayer.h"

#include "Editor/Code/VisualStudio.h"
#include "Scene/Systems/PhysicsSystem3D.h"
#include "Scene/Systems/SoftBodySystem.h"

#include "Editor/WeightPaint/WeightPaintSession.h"
#include "Editor/HairComb/HairCombSession.h"
#include "Editor/Commands/EditorActions.h"
#include "Plugins/PluginManager.h"
#include "Editor/Commands/EditorConsoleCommands.h"
#include "Panels/ContentBrowser/AssetFileOperations.h"
#include "Editor/Undo/UndoDocuments.h"
#include "Editor/Undo/UndoHistory.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/Undo/UndoShortcuts.h"
#include "Editor/Viewport/ViewportNavigation.h"
#include "Editor/Viewport/Rendering/ViewportRenderPasses.h"
#include "Editor/Viewport/Rendering/ViewportPicker.h"
#include "Editor/Viewport/Rendering/VulkanViewportView.h"

#include "Core/FrameProfiler.h"
#include "Renderer/Benchmark/FrameCounters.h"
#include "Input/InputManager.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Project/Settings/EngineSettings.h"
#include "Editor/Project/EditorSettings.h"
#include "Scene/Lighting/LightSystem.h"
#include "Scene/Systems/UISystem.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Renderer/Sky/Lightning.h"
#include "Scene/World/World.h"
#include "Renderer/Outline/OutlineRenderer.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"

#include <imgui.h>
#include <cstdlib>

namespace Lunex {

	namespace {
		constexpr uint32_t kInitialViewportWidth = 1280;
		constexpr uint32_t kInitialViewportHeight = 720;

		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		uint8_t HeldModifiers() {
			uint8_t modifiers = KeyModifiers::None;
			if (Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl)) modifiers |= KeyModifiers::Ctrl;
			if (Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift)) modifiers |= KeyModifiers::Shift;
			if (Input::IsKeyPressed(Key::LeftAlt) || Input::IsKeyPressed(Key::RightAlt)) modifiers |= KeyModifiers::Alt;
			return modifiers;
		}

		// Keys a text field uses with Ctrl (select all, clipboard, undo, word moves)
		bool IsTextEditingKey(KeyCode key) {
			switch (key) {
				case Key::A: case Key::C: case Key::V: case Key::X: case Key::Z: case Key::Y:
				case Key::Left: case Key::Right: case Key::Backspace: case Key::Delete: case Key::Home: case Key::End:
					return true;
				default: return false;
			}
		}
	}

	EditorLayer::EditorLayer()
		: Layer("EditorLayer"),
		m_ViewportPanel(m_Selection, m_EntityOperations),
		m_SceneHierarchyPanel(m_Selection, m_EntityOperations)
	{
	}

	// ============================================================================
	// SETUP
	// ============================================================================

	void EditorLayer::OnAttach() {
		LNX_PROFILE_FUNCTION();
		InitEngineServices();
		RegisterEditorActions();

		m_ToolbarPanel.LoadIcons();
		m_GizmoSettingsPanel.LoadIcons();
		m_SculptToolbar.LoadIcons();
		ConnectToolbar();
		ConnectViewport();
		ConnectMenuBar();
		ConnectAssetEditors();
		ConnectPreferences();

		FramebufferSpecification spec;
		spec.Attachments = { FramebufferTextureFormat::RGBA16F, FramebufferTextureFormat::RED_INTEGER, FramebufferTextureFormat::Depth };
		spec.Width = kInitialViewportWidth;
		spec.Height = kInitialViewportHeight;
		m_Framebuffer = Framebuffer::Create(spec);
		m_CameraPreview.Init();
		OutlineRenderer::Get().Initialize(kInitialViewportWidth, kInitialViewportHeight);
		Renderer2D::SetLineWidth(4.0f);

		// Plugins of the projects opened here get the editor's menus and frames
		Plugins::SetEditor(true);
		// An empty in-memory project always exists until the launcher opens one
		ProjectManager::New();
		ConnectSessions();
		m_Scenes.New();

		// Above the ground looking at the origin (not inside whatever sits there, grid not edge-on)
		m_EditorCamera.SetPosition(glm::vec3(4.0f, 3.0f, 6.0f));
		m_EditorCamera.LookAt(glm::vec3(0.0f, 0.75f, 0.0f));

		EditorConsoleCommands::Register(m_ConsolePanel, m_Scenes, m_Projects, [this] { m_ProjectLauncher.OpenCreate(); });
		UI::LogOutput::OnOpenSource = &AssetFiles::OpenSource;
		m_ConsolePanel.AddLog("Lunex Editor initialized", LogLevel::Info, "System");
		m_ConsolePanel.AddLog("Welcome! Type 'help' to see available commands", LogLevel::Info, "System");

		ConnectAutomation();
		ConnectLauncher();
		m_ProjectLauncher.Open();
		ShowProjectName();
	}

	void EditorLayer::OnDetach() {
		LNX_PROFILE_FUNCTION();
		VisualStudio::Shutdown();
		m_SceneViews.Flush();
		m_ViewportPanel.GetScatter().Save();
		OutlineRenderer::Get().Shutdown();
	}

	void EditorLayer::InitEngineServices() {
		JobSystemConfig jobs;
		jobs.NumWorkers = std::thread::hardware_concurrency() - 1;   // one core for the main thread
		jobs.NumIOWorkers = 2;
		jobs.EnableWorkStealing = true;
		jobs.EnableProfiling = true;
		JobSystem::Init(jobs);
		LNX_LOG_INFO("JobSystem initialized with {0} workers", jobs.NumWorkers);

		InputManager::Get().Initialize();
		EngineSettings::RegisterSections();   // render, post processing, physics: saved per project
	}

	void EditorLayer::RegisterEditorActions() {
		EditorActions::Register(EditorActionTargets{
			m_Scenes, m_Projects, m_Selection, m_EntityOperations, m_EditorCamera, m_SceneViews, m_GizmoOperation,
			m_ContentBrowserPanel, m_SceneHierarchyPanel, m_ViewportPanel, m_StatsPanel, m_OutlinePreferencesPanel.GetPreferences(),
			m_ConsolePanel, m_InputSettingsPanel,
			[this] { m_ProjectLauncher.OpenCreate(); }, [this] { m_CompileProject.Open(); }, [this] { m_Search.Open(); }, [this] { SaveAll(); } });
	}

	void EditorLayer::ConnectSessions() {
		m_Scenes.OnContextChanged = [this](const Ref<Scene>& scene) { SetSceneContext(scene); };
		m_Scenes.OnModeChanged = [this](SceneMode mode) { if (mode == SceneMode::Edit) m_MouseReleased = false; };
		m_Scenes.BeforeUse = [this] { m_SequencerPanel.EndFrame(); };
		m_Scenes.OnSaved = [this](const std::filesystem::path& previous) {
			m_ThumbnailCapture.RequestIn(2);   // refresh the launcher thumbnail
			m_Unsaved.OnSceneSaved(previous);
		};
		m_Scenes.OnOpened = [this] { m_Unsaved.OnSceneOpened(); };
		m_Scenes.Guard = [this](std::function<void()> discard, bool project) {
			m_Unsaved.Guard(std::move(discard), {}, project ? UnsavedWork::Scope::Everything : UnsavedWork::Scope::Scene);
		};
		m_Unsaved.Documents = [this] {
			OpenDocuments documents;
			m_MaterialGraphPanel.CollectDocuments(documents);
			m_BlueprintEditorPanel.CollectDocuments(documents);
			m_GeometryNodesPanel.CollectDocuments(documents);
			m_AnimGraphPanel.CollectDocuments(documents);
			m_BehaviorTreePanel.CollectDocuments(documents);
			m_NaturePanel.CollectDocuments(documents);
			m_HairStudioPanel.CollectDocuments(documents);
			m_SimulationPanel.CollectDocuments(documents);
			m_SoundGraphPanel.CollectDocuments(documents);
			m_SequencerPanel.CollectDocuments(documents);
			m_DataTablePanel.CollectDocuments(documents);
			return documents;
		};
		m_SourceFiles.OnModel = [this](const Ref<MeshAsset>& mesh) { m_EntityOperations.ReplaceMeshAsset(mesh); };
		m_Unsaved.OnRecovered = [this](const std::vector<std::filesystem::path>& files) {
			for (const std::filesystem::path& file : files)
				if (file.extension() == ".lumat") MaterialRegistry::Get().ReloadMaterialByPath(file);
			// The scene may hold what the other files had before
			if (!m_Scenes.Path().empty() && m_Scenes.IsEditing() && !m_Scenes.IsModified()) m_Scenes.Open(std::filesystem::path(m_Scenes.Path()));
		};
		m_Scenes.OnAskSavePath = [this](const std::filesystem::path& current, std::function<void(const std::filesystem::path&)> chosen,
			std::function<void()> cancelled) { m_SceneDialog.OpenToSave(current, std::move(chosen), std::move(cancelled)); };
		m_Scenes.OnAskOpenPath = [this](const std::filesystem::path& current, std::function<void(const std::filesystem::path&)> chosen) {
			m_SceneDialog.OpenToOpen(current, std::move(chosen));
		};
		m_Projects.OnLoaded = [this](const Ref<Project>& project) {
			m_Unsaved.CloseDocuments();
			m_SourceFiles.Reset();
			OnProjectLoaded(project);
		};
		m_Projects.OnMessage = [this](const std::string& message, bool error) {
			m_ConsolePanel.AddLog(message, error ? LogLevel::Error : LogLevel::Info, "Project");
		};
	}

	void EditorLayer::ConnectToolbar() {
		m_ToolbarPanel.SetOnPlayCallback([this] { m_Scenes.Play(); });
		m_ToolbarPanel.SetOnSimulateCallback([this] { m_Scenes.Simulate(); });
		m_ToolbarPanel.SetOnStopCallback([this] { m_Scenes.Stop(); });
		m_ToolbarPanel.SetOnPauseCallback([this] { m_Scenes.TogglePause(); });
		m_ToolbarPanel.SetOnStepCallback([this] { m_Scenes.StepFrame(); });
		m_ToolbarPanel.SetIsPausedQuery([this] { return m_Scenes.IsPaused(); });
	}

	void EditorLayer::ConnectViewport() {
		using Path = std::filesystem::path;
		m_ViewportPanel.SetViews(m_SceneViews);
		m_ViewportPanel.GetGameUI().SetLoading(m_Scenes.Loading());
		m_ViewportPanel.SetOnSceneDropCallback([this](const Path& path) { m_Scenes.RequestOpen(path); });
		m_ViewportPanel.SetOnModelDropCallback([this](const Path& path) { m_AssetPlacement.DropModel(path); });
		m_ViewportPanel.SetOnMeshAssetDropCallback([this](const Path& path) { m_AssetPlacement.DropMeshAsset(path); });
		m_ViewportPanel.SetOnNatureDropCallback([this](const Path& path) { m_AssetPlacement.DropNature(path); });
		m_ViewportPanel.SetOnHairDropCallback([this](const Path& path, Entity host) { m_AssetPlacement.DropHair(path, host); });
		m_HairStudioPanel.OnPlace = [this](const Path& path) {
			// (hair that is selected takes it in place of its own)
			Entity active = m_Selection.GetActive();
			if (active && active.HasComponent<HairComponent>()) active.GetComponent<HairComponent>().Asset = Project::StoredAssetPath(path.generic_string());
			else m_AssetPlacement.DropHair(path, active);
		};
		m_ViewportPanel.SetOnSimulationDropCallback([this](const Path& path, const glm::vec3& at) { m_AssetPlacement.DropSimulation(path, at); });
		m_SimulationPanel.OnPlace = [this](const Path& path) { m_AssetPlacement.DropSimulation(path, glm::vec3(0.0f)); };
		SculptSession::Get().OnSelect = [this](Entity entity) { m_Selection.Select(entity); };
		m_NaturePanel.OnPlace = [this](const Path& path) { m_AssetPlacement.DropNature(path); };
		m_NaturePanel.OnEditMaterial = [this](const Path& path) { if (auto material = MaterialRegistry::Get().LoadMaterial(path)) OpenMaterialNodes(material); };
		m_ViewportPanel.SetOnPrefabDropCallback([this](const Path& path) { m_AssetPlacement.DropPrefab(path); });
		m_ViewportPanel.GetScatter().Thumbnail = [this](const Path& path) { return m_ContentBrowserPanel.GetThumbnail(path); };
		m_ViewportPanel.SetOnFocusCallback([this] { FocusSelectedEntity(); });
		m_ViewportPanel.SetOnEditMaterialCallback([this](const Path& path) {
			if (auto material = MaterialRegistry::Get().LoadMaterial(path)) OpenMaterialNodes(material);
		});
		m_ViewportPanel.SetOnCameraToViewCallback([this] {
			if (m_Scenes.IsEditing()) ViewportNavigation::CameraToView(m_EditorCamera, *m_Scenes.Active(), m_Selection.GetActive());
		});
		m_MeshImportModal.SetOnImportCallback([this](const MeshImportResult& result, bool place) { m_AssetPlacement.OnImported(result, place); });
		m_AssetPlacement.OnMessage = [this](const std::string& category, const std::string& message, bool error) {
			m_ConsolePanel.AddLog(message, error ? LogLevel::Error : LogLevel::Info, category);
		};
	}

	void EditorLayer::ConnectMenuBar() {
		// File
		m_MenuBarPanel.SetOnNewProjectCallback([this] { m_ProjectLauncher.OpenCreate(); });
		m_MenuBarPanel.SetOnOpenProjectCallback([this] { m_Projects.RequestOpenWithDialog(); });
		m_MenuBarPanel.SetOnSaveProjectCallback([this] { m_Projects.Save(); });
		m_MenuBarPanel.OnSaveAll = [this] { SaveAll(); };
		m_MenuBarPanel.SetOnSaveProjectAsCallback([this] { m_Projects.SaveAs(); ShowProjectName(); });
		m_MenuBarPanel.SetOnNewSceneCallback([this] { m_Scenes.RequestNew(); });
		m_MenuBarPanel.SetOnOpenSceneCallback([this] { m_Scenes.RequestOpenWithDialog(); });
		m_MenuBarPanel.SetOnSaveSceneCallback([this] { m_Scenes.Save(); });
		m_MenuBarPanel.SetOnSaveSceneAsCallback([this] { m_Scenes.SaveAs(); });
		m_MenuBarPanel.SetOnExitCallback([this] { m_Unsaved.Guard([] { Application::Get().Close(); }); });

		// Edit
		m_MenuBarPanel.OnUndo = [this] { m_SequencerPanel.EndFrame(); UndoHistory::Get().Undo(); };
		m_MenuBarPanel.OnRedo = [this] { m_SequencerPanel.EndFrame(); UndoHistory::Get().Redo(); };
		m_MenuBarPanel.CanUndo = [this] { return m_Scenes.IsEditing() && UndoHistory::Get().CanUndo(); };
		m_MenuBarPanel.CanRedo = [this] { return m_Scenes.IsEditing() && UndoHistory::Get().CanRedo(); };
		m_MenuBarPanel.OnOpenHistory = [this] { m_ShowHistory = true; };
		m_MenuBarPanel.OnSearch = [this] { m_Search.Open(); };
		m_MenuBarPanel.GetRecentProjects = [this] { return m_ProjectLauncher.GetRecentProjects(); };
		m_MenuBarPanel.OnOpenRecentProject = [this](const std::filesystem::path& project) { m_Projects.RequestOpen(project); };
		m_Search.OnEntity = [this](Entity entity) {
			m_Selection.Select(entity);
			FocusSelectedEntity();
		};
		m_MenuBarPanel.OnCut = [this] { m_EntityOperations.CutToClipboard(); };
		m_MenuBarPanel.OnCopy = [this] { m_EntityOperations.CopyToClipboard(); };
		m_MenuBarPanel.OnPaste = [this] { m_EntityOperations.Paste(); };
		m_MenuBarPanel.CanCopy = [this] { return m_Scenes.IsEditing() && !m_Selection.IsEmpty(); };
		m_MenuBarPanel.CanPaste = [this] { return m_Scenes.IsEditing() && m_EntityOperations.CanPaste(); };
		m_MenuBarPanel.OnToggleStats = [this] { if (!EditorLayouts::BringForward("Stats")) m_StatsPanel.Toggle(); };
		m_MenuBarPanel.OnToggleSceneCost = [this] { if (!EditorLayouts::BringForward("Scene Cost")) m_SceneCostPanel.Toggle(); };
		m_MenuBarPanel.IsSceneCostOpen = [this] { return m_SceneCostPanel.IsOpen(); };
		m_SceneCostPanel.OnSelect = [this](const std::vector<Entity>& entities) { m_Selection.Set(entities); };
		m_MenuBarPanel.OnToggleConsole = [this] { if (!EditorLayouts::BringForward("Console")) m_ConsolePanel.Toggle(); };
		m_MenuBarPanel.IsConsoleOpen = [this] { return m_ConsolePanel.IsOpen(); };
		m_MenuBarPanel.IsStatsOpen = [this] { return m_StatsPanel.IsOpen(); };
		m_MenuBarPanel.OnToggleTimeline = [this] { m_TimelinePanel.SetOpen(!m_TimelinePanel.IsOpen()); };
		m_MenuBarPanel.IsTimelineOpen = [this] { return m_TimelinePanel.IsOpen(); };

		// Windows
		m_MenuBarPanel.SetOnOpenInputSettingsCallback([this] { m_InputSettingsPanel.Open(); });
		m_MenuBarPanel.SetOnOpenJobSystemPanelCallback([this] { if (!EditorLayouts::BringForward("Job System Monitor")) m_JobSystemPanel.Toggle(); });
		m_MenuBarPanel.SetOnOpenAnimationEditorCallback([this] { if (!EditorLayouts::BringForward("Animation Editor")) m_AnimationEditorPanel.Toggle(); });
		m_MenuBarPanel.SetOnOpenOutlinePreferencesCallback([this] { if (!EditorLayouts::BringForward("Outline Preferences")) m_OutlinePreferencesPanel.Toggle(); });
		m_MenuBarPanel.OnOpenAudio = [this] { if (!EditorLayouts::BringForward("Audio")) m_AudioMixerPanel.Toggle(); };
		m_MenuBarPanel.OnTakePicture = [this] { m_Picture.Open(); };
		m_MenuBarPanel.OnOpenMultiplayer = [this] { if (!EditorLayouts::BringForward("Multiplayer")) m_MultiplayerPanel.Toggle(); };
		m_MultiplayerPanel.OnSelect = [this](Entity entity) { m_Selection.Select(entity); };
		m_MenuBarPanel.OnOpenUIEditor = [this] { if (!EditorLayouts::BringForward("UI Editor")) m_UIEditorPanel.Toggle(); };
		m_MenuBarPanel.OnOpenSequencer = [this] { if (!EditorLayouts::BringForward("###SequencerPanel")) m_SequencerPanel.Toggle(); };
		m_MenuBarPanel.OnOpenPlugins = [this] { if (!EditorLayouts::BringForward("Plugins")) m_PluginManagerPanel.Toggle(); };
		m_UIEditorPanel.GameImage = [this]() -> uint64_t {
			return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan ? VulkanSceneRenderer::Get().GetOutputTextureID() : m_Framebuffer->GetColorAttachmentRendererID();
		};

		// Build: the project into a game (what is open is saved first: the export reads the files)
		m_MenuBarPanel.OnCompileProject = [this] { m_CompileProject.Open(); };
		m_CompileProject.OnSaveBeforeCompile = [this] { if (m_Scenes.IsEditing()) m_Projects.Save(); };
		m_CompileProject.OnMessage = [this](const std::string& message, bool error) {
			m_ConsolePanel.AddLog(message, error ? LogLevel::Error : LogLevel::Info, "Build");
		};
		m_MenuBarPanel.OnOpenVersionControl = [this] {
			auto project = ProjectManager::GetActiveProject();
			if (!project) { m_ConsolePanel.AddLog("Open a project first", LogLevel::Warning, "Project"); return; }
			CaptureProjectThumbnail();   // the cover of the next commit
			m_ProjectLauncher.OpenVersionControl(project->GetProjectPath(), "Commits take what is saved: Ctrl+S first");
		};
	}

	void EditorLayer::ConnectAssetEditors() {
		// Materials: double-click in the content browser, Edit in the inspector
		m_ContentBrowserPanel.SetOnMaterialOpenCallback([this](const std::filesystem::path& path) {
			if (auto material = MaterialRegistry::Get().LoadMaterial(path)) OpenMaterialNodes(material);
		});
		m_PropertiesPanel.SetOnRevealAssetCallback([this](const std::filesystem::path& path) { m_ContentBrowserPanel.Reveal(path); });
		m_PropertiesPanel.SetOnMaterialEditCallback([this](Ref<MaterialAsset> material) { OpenMaterialNodes(material); });
		// A saved material gets a new thumbnail (memory and disk cache)
		m_MaterialGraphPanel.SetOnSavedCallback([this](const std::filesystem::path& path) {
			m_ContentBrowserPanel.InvalidateMaterialThumbnail(path);
			m_ContentBrowserPanel.InvalidateThumbnailDiskCache(path);
		});

		m_ContentBrowserPanel.SetOnSceneOpenCallback([this](const std::filesystem::path& path) { m_Scenes.RequestOpen(path); });
		// Model files: the import dialog (the asset is not placed); mesh assets: imported again
		m_ContentBrowserPanel.SetOnModelImportCallback([this](const std::vector<std::filesystem::path>& paths) { m_AssetPlacement.ImportModels(paths, false); });
		m_ContentBrowserPanel.SetOnMeshReimportCallback([this](const std::filesystem::path& path) { m_AssetPlacement.ReimportMesh(path); });
		// Animations open on the selected entity
		m_ContentBrowserPanel.SetOnAnimationOpenCallback([this](const std::filesystem::path& path) {
			if (Entity selected = m_Selection.GetActive()) m_AnimationEditorPanel.SetSelectedEntity(selected);
			m_AnimationEditorPanel.OpenAsset(path);
		});
	}

	void EditorLayer::ConnectPreferences() {
		// Saved with the project (ProjectAutosave writes the changes)
		EditorSettings::RegisterSections({ m_OutlinePreferencesPanel.GetPreferences(), m_GizmoSettingsPanel,
			m_ContentBrowserPanel.GetPreferences(), m_FramePacing.GetPreferences() });
		SettingsContext& settings = m_SettingsPanel.GetContext();
		settings.OnOpenScene = [this](const std::filesystem::path& path) { m_Scenes.RequestOpen(path); };
		settings.Overlays = &m_OutlinePreferencesPanel.GetPreferences();
		settings.Pacing = &m_FramePacing.GetPreferences();
		settings.Viewport = &m_ViewportPanel.GetSettings();
		settings.OnGraphicsAPISwitch = [this](bool vulkan) { SwitchGraphicsAPI(vulkan); };
		settings.OnOpenWorldNodes = [this] {
			if (auto project = ProjectManager::GetActiveProject()) m_WorldNodesPanel.SetProjectAssets(project->GetAssetDirectory());
			m_WorldNodesPanel.Open();
		};
	}

	void EditorLayer::ConnectLauncher() {
		m_ProjectLauncher.SetOnOpenProject([this](const std::filesystem::path& path) { m_Projects.RequestOpen(path); });
		m_ProjectLauncher.SetOnBrowseProject([this] { m_Projects.RequestOpenWithDialog(); });
		m_ProjectLauncher.SetOnCreateProject([this](const std::string& name, const std::filesystem::path& location, ProjectTemplate start) {
			m_Projects.RequestCreate(name, location, start);
		});
	}

	void EditorLayer::ConnectAutomation() {
		auto connect = [this](auto& automation) {
			if (!automation.Load()) return;
			automation.OnOpenScene = [this](const std::filesystem::path& path) { m_Scenes.Open(path); };
			automation.OnPlay = [this] { m_Scenes.Play(); };
			automation.OnStop = [this] { m_Scenes.Stop(); };
			automation.OnFinished = [] { Application::Get().Close(); };
		};
		connect(m_Benchmark);
		connect(m_Soak);
		// What is measured starts from everything loaded: those open projects and scenes at once
		if (!m_Benchmark.IsActive() && !m_Soak.IsActive()) {
			m_Projects.Present = [this](const std::filesystem::path& file, std::function<bool()> open, ProjectController::Work work) {
				m_Loading.OpenProject(file, std::move(open), std::move(work));
			};
			m_Scenes.OnOpenRequested = [this](const std::filesystem::path& file) { m_Loading.OpenScene(file); };
		}

		// OpenGL: the benchmark draws through the editor camera, so Play is simulated, and it takes the finished image
		m_Benchmark.OnSimulate = [this] { m_Scenes.Simulate(); };

		m_Unsaved.SetAsks(!m_Benchmark.IsActive() && !m_Soak.IsActive());
		m_Unsaved.SetRecovers(!m_Benchmark.IsActive() && !m_Soak.IsActive());

		// UI tests: clicks, keys and pictures of the editor (LUNEX_UITEST)
		if (m_UiTest.Load()) {
			// The question stays: a script can answer it. Autosave and recovery only for the tests about them
			const char* autosave = std::getenv("LUNEX_UITEST_AUTOSAVE");
			m_Unsaved.SetRecovers(autosave != nullptr, autosave ? static_cast<float>(std::atof(autosave)) : 120.0f);
			// (LUNEX_UITEST_LOADING: from the start, to see how it loads)
			m_UiTest.IsReady = [this] { return std::getenv("LUNEX_UITEST_LOADING") || (Project::GetActive() && !Project::GetActiveAssetDirectory().empty() && !m_Loading.IsActive()); };
			m_UiTest.OnImport = [this](const std::vector<std::filesystem::path>& files) {
				if (files.size() == 1 && files[0].extension() == Plugins::kPackageExtension) m_PluginManagerPanel.OpenPackage(files[0]);
				else m_AssetPlacement.ImportModels(files, true);
			};
			m_UiTest.OnOpenScene = [this](const std::filesystem::path& path) { m_Loading.OpenScene(Project::GetActiveAssetDirectory() / path); };
			m_UiTest.OnSaveProjectAs = [this](const std::filesystem::path& file) { m_Projects.SaveAs(file); };
			m_UiTest.OnPlay = [this] { m_Scenes.Play(); };
			m_UiTest.OnSimulate = [this] { m_Scenes.Simulate(); };
			m_UiTest.OnStop = [this] { m_Scenes.Stop(); };
			m_UiTest.OnPicture = [this](const std::filesystem::path& file, const glm::ivec2& size, int frames) { m_Picture.Take(file, size, frames); };
			m_UiTest.OnCamera = [this](const glm::vec3& eye, const glm::vec3& target, float fov) {
				if (fov > 0.0f) m_EditorCamera.SetFieldOfView(fov);
				m_EditorCamera.SetPosition(eye);
				m_EditorCamera.LookAt(target);
			};
			m_UiTest.IsTakingPicture = [this] { return m_Picture.IsActive(); };
			m_UiTest.OnPause = [this] { m_Scenes.TogglePause(); };
			m_UiTest.OnFinished = [] { Application::Get().Close(); };
			m_UiTest.OnSelect = [this](const std::string& name) {
				Ref<Scene> scene = m_Scenes.Active();
				if (!scene) return false;
				for (auto handle : scene->GetAllEntitiesWith<TagComponent>()) {
					Entity entity{ handle, scene.get() };
					if (entity.GetComponent<TagComponent>().Tag != name) continue;
					m_Selection.Clear();
					m_Selection.Select(entity);
					return true;
				}
				return false;
			};
		}
		m_Benchmark.OnCaptureView = [this](const std::filesystem::path& path) {
			if (auto* fb = m_Framebuffer->GetRHIFramebuffer())
				if (Ref<RHI::RHITexture2D> color = fb->GetColorAttachment(0)) RenderBenchmark::WriteImage(path, *color);
		};
	}

	// ============================================================================
	// FRAME
	// ============================================================================

	void EditorLayer::OnUpdate(Timestep ts) {
		LNX_PROFILE_FUNCTION();
		m_FramePacing.Wait(!m_Scenes.IsEditing() || m_Loading.IsActive() || m_Benchmark.IsActive() || m_Soak.IsActive() || m_UiTest.IsActive() || m_Picture.IsActive());
		if (m_Soak.IsActive()) m_Soak.Update(ts, m_Scenes.Active().get());
		ts = m_Benchmark.BeginFrame(ts);

		FrameProfiler::BeginFrame(ts.GetMilliseconds());
		JobSystem::Get().FlushMainThreadCommands(0);   // results of worker jobs for the main thread

		m_Dockspace.Update();
		m_Loading.Update();
		if (m_Loading.HoldsViewport()) return;
		if (!m_Loading.IsActive() && !m_Benchmark.IsActive() && !m_Soak.IsActive()) m_SourceFiles.Update(ts, m_Scenes.Active().get(), m_Scenes.IsEditing());

		if (m_Scenes.IsEditing() || m_Scenes.IsPlaying()) m_ScriptCompiler.Update(ts, m_Scenes.Active().get(), m_Scenes.IsPlaying());
		InputManager::Get().Update(ts);

		if (m_Scenes.IsEditing()) {   // (the lightning that the World page tries; a running scene moves its own)
			WorldLightning::Get().Eye = m_EditorCamera.GetPosition();
			WorldLightning::Get().Ahead = m_EditorCamera.GetForwardDirection();
			WorldLightning::AdvanceCalled(ts);
		}
		World::Get().ApplyIfChanged();   // the World graph (Settings > World, World Nodes, undo) into the sky
		ResizeViewport();
		RenderViewport(ts);
		ReportFrameCounters();
		if (m_Loading.IsActive()) return;   // (a thumbnail without its shaders would stay so)
		RenderPreviews(ts);

		if (m_ThumbnailCapture.Tick()) CaptureProjectThumbnail();
		// A running game or a benchmark run (its test settings) is never written into the project
		m_ProjectAutosave.Update(ts, !m_Scenes.IsEditing() || m_Benchmark.IsActive());
	}

	void EditorLayer::ResizeViewport() {
		m_ViewportSize = m_Picture.SizeOr(m_ViewportPanel.GetViewportSize());
		if (!IsVulkan()) m_Benchmark.OverrideViewportSize(m_ViewportSize);   // (Vulkan: its view is overridden)
		const uint32_t width = static_cast<uint32_t>(m_ViewportSize.x);
		const uint32_t height = static_cast<uint32_t>(m_ViewportSize.y);
		m_Scenes.SetViewportSize(width, height);

		const FramebufferSpecification& spec = m_Framebuffer->GetSpecification();
		if (width == 0 || height == 0 || (spec.Width == width && spec.Height == height)) return;
		m_Framebuffer->Resize(width, height);
		m_EditorCamera.SetViewportSize(m_ViewportSize.x, m_ViewportSize.y);
		m_Scenes.Active()->OnViewportResize(width, height);
		OutlineRenderer::Get().OnViewportResize(width, height);
		if (DeferredRenderer::IsEnabled()) DeferredRenderer::OnViewportResize(width, height);
	}

	void EditorLayer::RenderViewport(Timestep ts) {
		ViewportRenderPasses::BeginFrame(*m_Framebuffer, m_ViewportSize);

		if (!m_Scenes.IsPlaying()) {
			m_EditorCamera.SetAllowFlyCamera(m_ViewportPanel.IsViewportHovered() && !m_ViewportPanel.IsTransforming());
			m_EditorCamera.OnUpdate(ts);
		}
		if (m_Scenes.IsEditing()) m_SceneViews.Update(ts.GetSeconds(), m_Scenes.Path(), *m_Scenes.Active(), m_EditorCamera);
		// The sequence at the playhead, and the view through its cameras (taken out again in EndFrame)
		m_SequencerPanel.OnUpdate(m_Scenes.Active(), m_Scenes.IsEditing(), ts.GetSeconds(), m_EditorCamera);
		Plugins::EditorUpdate(ts.GetSeconds());
		UpdateCameraLock();
		ShowOverlays(*m_Scenes.Active(), m_ViewportPanel.GetSettings().ShowOverlays && !m_Scenes.IsPlaying() && !m_Picture.HidesOverlays());
		if (!IsVulkan()) {   // OpenGL draws through the editor camera
			m_Benchmark.Animate(*m_Scenes.Active());
			m_Benchmark.OverrideCamera(m_EditorCamera);
		}
		if (m_Scenes.IsEditing()) m_AnimationEditorPanel.OnUpdate(ts.GetSeconds());   // the edited pose, before skinning
		{
			ProfileScope scope("Scene (systems + geometry)");
			m_Scenes.SetHeard(m_ViewportPanel.GetSettings().HearScene);
			CarrySelection();
			m_Scenes.Update(ts, m_EditorCamera);
		}
		ViewportRenderPasses::AfterSceneUpdate(*m_Scenes.Active(), m_Scenes.Mode(), m_EditorCamera, m_Framebuffer,
			m_ViewportPanel.GetSettings().Shading, m_Selection);

		// Scene changes the game asked for, once its frame is simulated (may replace the active scene)
		m_Scenes.ProcessRuntimeRequests();
		Scene& scene = *m_Scenes.Active();

		const glm::vec2* bounds = m_ViewportPanel.GetViewportBounds();
		const std::optional<glm::ivec2> mouse = ViewportPicker::MousePixel(bounds[0], bounds[1]);
		const std::optional<glm::ivec4> boxRequest = m_ViewportPanel.GetBoxSelection().TakeRequest();

		if (IsVulkan()) RenderVulkanScene(scene, mouse, boxRequest);

		m_HoveredEntity = ViewportPicker::HoveredEntity(scene, *m_Framebuffer, mouse);
		ResolveBoxSelection(boxRequest);
		m_ViewportPanel.SetHoveredEntity(m_HoveredEntity);
		m_StatsPanel.SetHoveredEntity(m_HoveredEntity);
		m_StatsPanel.SetContext(m_Scenes.Active());
		m_SceneCostPanel.SetContext(m_Scenes.Active());

		// OpenGL: drawn over the finished image (after reading the entity IDs under the mouse)
		if (!IsVulkan()) RenderOverlays();
		m_Framebuffer->Unbind();
		if (!IsVulkan()) m_Benchmark.EndFrame();
	}

	void EditorLayer::RenderVulkanScene(Scene& scene, const std::optional<glm::ivec2>& mouse, const std::optional<glm::ivec4>& boxRequest) {
		if (m_ViewportSize.x <= 0.0f || m_ViewportSize.y <= 0.0f) return;
		// Editing behind another tab (a blueprint, a material) nobody sees it, and it is most of the frame
		if (!m_ViewportPanel.IsVisible() && m_Scenes.IsEditing() && !m_Loading.IsActive() && !m_Picture.IsActive() && !m_Benchmark.IsActive() && !m_Soak.IsActive()) return;

		ViewportViewRequest request;
		request.Mode = m_Scenes.Mode();
		request.Size = m_ViewportSize;
		request.Shading = m_ViewportPanel.GetSettings().Shading;
		request.Overlays = m_ViewportPanel.GetSettings().ShowOverlays && !m_Picture.HidesOverlays();
		request.Mouse = mouse;
		request.PickRect = boxRequest;
		VulkanRenderView view = BuildVulkanViewportView(scene, m_EditorCamera, m_Selection, request);

		// Debug and collider overlays go through Renderer2D: recorded before the scene is drawn
		RenderOverlays();
		m_Benchmark.Animate(scene);
		m_Benchmark.Override(view);
		if (m_Soak.IsActive()) m_Soak.Override(view.Width, view.Height);
		{
			ProfileScope scope("Vulkan scene");
			VulkanSceneRenderer::Get().Render(scene, view);
		}
		m_Picture.AfterRender();
		m_Benchmark.EndFrame();
	}

	// Simulating, what the gizmo or G / R / S move goes with the hand: its body pushes what it meets, and falls when let go
	void EditorLayer::CarrySelection() {
		if (m_Scenes.Mode() != SceneMode::Simulate) return;
		Scene& scene = *m_Scenes.Active();
		std::vector<entt::entity> carried;
		if (m_ViewportPanel.IsMovingSelection())
			for (Entity chosen : m_Selection.GetAll()) {
				std::vector<Entity> all{ chosen };
				for (size_t i = 0; i < all.size(); i++) {
					Entity entity = all[i];
					for (Entity child : scene.GetChildren(entity)) all.push_back(child);
					// (a child that moves by itself is not taken along by its parent)
					const auto* body = entity.HasComponent<Rigidbody3DComponent>() ? &entity.GetComponent<Rigidbody3DComponent>() : nullptr;
					if (body && (i == 0 || body->Type != Rigidbody3DComponent::BodyType::Dynamic)) carried.push_back(entity);
				}
				if (chosen.HasComponent<SoftBodyComponent>()) SoftBodySystem::SetVelocity(chosen.GetComponent<SoftBodyComponent>(), glm::vec3(0.0f), glm::vec3(0.0f));
			}
		if (auto* physics = scene.GetSystem<PhysicsSystem3D>()) physics->SetCarried(carried);
	}

	// The camera locked to the view follows the editor camera (Blender: Lock Camera to View)
	void EditorLayer::UpdateCameraLock() {
		bool& wanted = m_ViewportPanel.GetSettings().LockCameraToView;
		if (!m_Scenes.IsEditing()) wanted = false;
		if (!m_CameraLock.Update(wanted, m_EditorCamera, *m_Scenes.Active(), m_Selection.GetActive())) {
			if (wanted) LNX_LOG_WARN("Lock Camera to View: select a camera or give the scene a primary one");
			wanted = false;
		}
	}

	// Grid, icons, frustums and light gizmos of the scene renderer (the outlines and colliders: RenderOverlays)
	void EditorLayer::ShowOverlays(Scene& scene, bool show) {
		if (auto* renderSystem = scene.GetSystem<SceneRenderSystem>()) {
			SceneRenderSettings& settings = renderSystem->GetSettings();
			settings.RenderGrid = show;
			settings.RenderBillboards = show;
			settings.RenderGizmos = show;
			settings.ReachOfAll = false;
			settings.ReachOf.clear();
			for (Entity entity : m_Selection.GetAll()) settings.ReachOf.push_back(static_cast<entt::entity>(entity));
		}
	}

	void EditorLayer::RenderOverlays() {
		ProfileScope scope("Selection / debug overlay", !IsVulkan());
		OverlaySettings settings;
		const OverlayPreferences& preferences = m_OutlinePreferencesPanel.GetPreferences();
		settings.Colliders2D = preferences.ShowColliders2D;
		settings.Colliders3D = preferences.ShowColliders3D;
		settings.Navigation = preferences.ShowNavigation;
		settings.Collider2DColor = preferences.Collider2DColor;
		settings.Collider3DColor = preferences.Collider3DColor;
		settings.OutlineColor = preferences.OutlineColor;
		settings.ColliderLineWidth = preferences.ColliderLineWidth;
		settings.GizmoLineWidth = preferences.GizmoLineWidth;
		settings.Visible = m_ViewportPanel.GetSettings().ShowOverlays && !m_Picture.HidesOverlays();
		m_OverlayRenderer.Render(*m_Scenes.Active(), m_Scenes.Mode(), m_EditorCamera, m_Selection, *m_Framebuffer, settings);
	}

	void EditorLayer::ResolveBoxSelection(const std::optional<glm::ivec4>& glRequest) {
		std::vector<int> ids;
		if (ViewportPicker::BoxEntities(*m_Framebuffer, glRequest, ids))
			m_ViewportPanel.GetBoxSelection().Resolve(m_Selection, *m_Scenes.Active(), ids);
	}

	// Material editor preview and the selected camera's view (after the main view: they reset its stats)
	void EditorLayer::RenderPreviews(Timestep ts) {
		ProfileScope scope("Previews (materials, camera)", true);
		m_MaterialGraphPanel.OnUpdate(ts.GetSeconds());
		m_WorldNodesPanel.OnUpdate();
		m_SimulationPanel.OnUpdate(ts.GetSeconds());

		Entity selected = m_Selection.GetActive();
		if (m_Scenes.IsEditing() && selected && selected.HasComponent<CameraComponent>())
			m_CameraPreview.Render(*m_Scenes.Active(), selected, m_EditorCamera);
	}

	// ============================================================================
	// USER INTERFACE
	// ============================================================================

	void EditorLayer::OnImGuiRender() {
		LNX_PROFILE_FUNCTION();
		ProfileScope uiScope("Editor UI (ImGui build)");

		m_Dockspace.Begin();
		ShowSceneName();
		{ ProfileScope scope("MenuBar"); m_MenuBarPanel.OnImGuiRender(); }
		m_Search.OnImGuiRender(m_MenuBarPanel, m_Scenes.Active().get(), m_ContentBrowserPanel);
		RenderPanels();

		Entity selected = m_Selection.GetActive();
		m_PropertiesPanel.SetSelectedEntity(selected);
		const bool cameraSelected = selected && selected.HasComponent<CameraComponent>() && m_Scenes.IsEditing();
		{
			ProfileScope scope("Viewport panel");
			m_ViewportPanel.OnImGuiRender(m_Framebuffer, cameraSelected ? m_CameraPreview.GetFramebuffer() : nullptr,
				m_EditorCamera, m_GizmoOperation, m_ToolbarPanel, m_Scenes.Mode(), (bool)m_Scenes.Active(), m_GizmoSettingsPanel);
			// Floating over the viewport: the pivot / orientation buttons, or the brushes in Sculpt mode
			if (!m_ViewportPanel.IsVisible()) {}
			else if (SculptSession::Get().IsSculpting())
				m_SculptToolbar.OnImGuiRender(SculptSession::Get(), m_ViewportPanel.GetViewportBounds()[0], m_ViewportSize, m_Scenes.IsEditing());
			else if (SculptSession::Get().IsWeightPainting())
				m_WeightPaintToolbar.OnImGuiRender(WeightPaintSession::Get(), m_ViewportPanel.GetViewportBounds()[0], m_ViewportSize,
					m_ViewportPanel.GetModeHeaderBottom(), m_Scenes.IsEditing());
			else if (SculptSession::Get().IsHairCombing())
				m_HairCombToolbar.OnImGuiRender(HairCombSession::Get(), m_ViewportPanel.GetViewportBounds()[0], m_ViewportSize,
					m_ViewportPanel.GetModeHeaderBottom(), m_Scenes.IsEditing());
			else if (!SculptSession::Get().IsScattering()) m_GizmoSettingsPanel.OnImGuiRender(m_ViewportPanel.GetViewportBounds()[0], m_ViewportSize,
				!m_Scenes.IsPlaying() && m_Scenes.Active(), SculptSession::Get().IsPosing() ? 96.0f : 60.0f);
		}

		m_SequencerPanel.EndFrame();
		UndoShortcuts::Update(m_Scenes, m_ViewportPanel.IsTransforming() || m_Unsaved.IsAsking() || m_SceneDialog.IsOpen(), &m_ShowHistory);
		m_Dockspace.End();

		// Startup project browser: last, so it covers the editor (floating toolbars included)
		m_ProjectLauncher.OnImGuiRender();

		const float deltaSeconds = ImGui::GetIO().DeltaTime;
		m_Scenes.TrackChanges(deltaSeconds);
		bool idle = !m_Loading.IsActive() && !ImGui::IsAnyItemActive() && !m_ViewportPanel.IsTransforming() && !ImGui::GetDragDropPayload();
		for (int button = 0; button < ImGuiMouseButton_COUNT; button++) idle = idle && !ImGui::IsMouseDown(button);
		m_Unsaved.Update(deltaSeconds, idle);
		m_Unsaved.OnImGuiRender();
		m_SceneDialog.OnImGuiRender();   // after: its Save may have asked for it
		m_Loading.OnImGuiRender();
	}

	void EditorLayer::RenderPanels() {
		{ ProfileScope scope("SceneHierarchy"); m_SceneHierarchyPanel.OnImGuiRender(); }
		{ ProfileScope scope("Properties"); m_PropertiesPanel.OnImGuiRender(); }
		m_ContentBrowserPanel.PauseThumbnails(m_Loading.IsActive());
		{ ProfileScope scope("ContentBrowser"); m_ContentBrowserPanel.OnImGuiRender(); }
		{ ProfileScope scope("MaterialGraph"); m_MaterialGraphPanel.OnImGuiRender(); }
		m_BlueprintEditorPanel.SetContext(m_Scenes.Active());
		m_BlueprintEditorPanel.OnImGuiRender();
		m_GeometryNodesPanel.SetContext(m_Scenes.Active());
		m_GeometryNodesPanel.OnImGuiRender();
		m_AnimGraphPanel.SetContext(m_Scenes.Active());
		m_AnimGraphPanel.OnImGuiRender();
		m_BehaviorTreePanel.SetContext(m_Scenes.Active());
		m_BehaviorTreePanel.OnImGuiRender();
		m_NaturePanel.OnImGuiRender();
		m_HairStudioPanel.OnImGuiRender();
		m_SimulationPanel.OnImGuiRender();
		m_DataTablePanel.OnImGuiRender();
		m_CloudMapPanel.OnImGuiRender();
		m_SequencerPanel.OnImGuiRender();
		m_PluginManagerPanel.OnImGuiRender();
		m_AudioMixerPanel.OnImGuiRender();
		m_UIEditorPanel.SetContext(m_Scenes.Active(), m_Scenes.IsEditing());
		m_UIEditorPanel.OnImGuiRender();
		m_CompileProject.OnImGuiRender();
		m_AudioEditorPanel.OnImGuiRender();
		m_SoundGraphPanel.OnImGuiRender();
		m_MusicEditorPanel.OnImGuiRender();

		// The animation editor follows the selection (only rigged entities retarget it)
		Entity selected = m_Selection.GetActive();
		m_AnimationEditorPanel.SetContext(m_Scenes.IsEditing() ? m_Scenes.Active() : nullptr);
		if (selected && selected.HasComponent<AnimatorComponent>()) m_AnimationEditorPanel.SetSelectedEntity(selected);
		m_AnimationEditorPanel.OnImGuiRender();
		// Playback timeline, docked above the content browser
		m_TimelinePanel.SetContext(m_Scenes.Active(), !m_Scenes.IsEditing());
		m_TimelinePanel.SetSelectedEntity(selected);
		m_TimelinePanel.OnImGuiRender();

		{ ProfileScope scope("Stats"); m_StatsPanel.OnImGuiRender(); }
		{ ProfileScope scope("Scene Cost"); m_SceneCostPanel.OnImGuiRender(); }
		// (only the OpenGL renderer fills it while drawing; the panels count the lights)
		if (IsVulkan() && m_Scenes.Active()) LightSystem::Get().SyncFromScene(m_Scenes.Active().get(), false);
		{ ProfileScope scope("Settings"); m_SettingsPanel.OnImGuiRender(); }
		UndoDocuments::TrackGraph("World", World::Get().GetGraph(), {});
		m_WorldNodesPanel.OnImGuiRender();
		{ ProfileScope scope("Console"); m_ConsolePanel.OnImGuiRender(); }
		m_InputSettingsPanel.OnImGuiRender();
		{ ProfileScope scope("JobSystem"); m_JobSystemPanel.OnImGuiRender(); }
		m_MultiplayerPanel.OnImGuiRender();
		m_Picture.OnImGuiRender();
		m_MeshImportModal.OnImGuiRender();
		m_OutlinePreferencesPanel.OnImGuiRender();
	}

	// ============================================================================
	// INPUT
	// ============================================================================

	void EditorLayer::OnEvent(Event& e) {
		// The wheel only zooms the viewport camera while the mouse is over the viewport
		// (scrolling the node editor, inspector or content browser must not zoom the scene)
		const bool scrollElsewhere = e.GetEventType() == EventType::MouseScrolled && !m_ViewportPanel.IsViewportHovered();
		if (!scrollElsewhere && !m_Scenes.IsPlaying() && !m_ViewportPanel.IsHoldingBody()) m_EditorCamera.OnEvent(e);

		EventDispatcher dispatcher(e);
		// Files dropped on the window: a plugin is installed wherever it falls, never copied as an asset
		dispatcher.Dispatch<FileDropEvent>([this](FileDropEvent& drop) {
			for (const std::string& file : drop.GetPaths())
				if (std::filesystem::path(file).extension() == Plugins::kPackageExtension) { m_PluginManagerPanel.OpenPackage(file); return true; }
			return false;
		});
		if (!e.m_Handled) m_ContentBrowserPanel.OnEvent(e);

		if (!e.m_Handled) dispatcher.Dispatch<FileDropEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnFileDrop));
		dispatcher.Dispatch<KeyPressedEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnKeyPressed));
		dispatcher.Dispatch<KeyReleasedEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnKeyReleased));
		dispatcher.Dispatch<MouseButtonPressedEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnMouseButtonPressed));
		dispatcher.Dispatch<WindowCloseEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnWindowClose));
	}

	bool EditorLayer::OnFileDrop(FileDropEvent& e) {
		if (!m_ViewportPanel.IsVisible()) return false;
		// The hover state is from the last frame, and no frame sees the mouse while the system drags
		// over the window: the cursor where the files landed counts too
		bool overViewport = m_ViewportPanel.IsViewportHovered();
		if (!overViewport) {
			const auto [x, y] = Input::GetMousePosition();
			const ImVec2 window = ImGui::GetMainViewport()->Pos;
			const glm::vec2 mouse = { window.x + x, window.y + y };
			const glm::vec2* bounds = m_ViewportPanel.GetViewportBounds();
			overViewport = mouse.x >= bounds[0].x && mouse.y >= bounds[0].y && mouse.x < bounds[1].x && mouse.y < bounds[1].y;
		}
		if (!overViewport) return false;

		std::vector<std::filesystem::path> models;
		for (const std::string& file : e.GetPaths())
			if (MeshImporter::IsSupported(file)) models.emplace_back(file);
		if (models.empty()) return false;
		m_AssetPlacement.ImportModels(models, true);
		return true;
	}

	bool EditorLayer::OnKeyPressed(KeyPressedEvent& e) {
		if (e.GetRepeatCount() > 0 || m_Unsaved.IsAsking() || m_SceneDialog.IsOpen() || m_Loading.IsActive()) return false;
		// G / R / S running: the keyboard belongs to it (axis locks, typed amounts, Enter / Escape)
		if (m_ViewportPanel.IsModalTransformActive()) return false;

		const KeyCode key = e.GetKeyCode();
		const uint8_t modifiers = HeldModifiers();

		// The game has the mouse: Escape gives it back to the editor, a click on the viewport takes it again
		if (key == Key::Escape && m_Scenes.IsPlaying() && Input::IsCursorLocked()) {
			Input::SetCursorLocked(false);
			m_MouseReleased = true;
		}

		// A text field has the keyboard: only Ctrl chords it does not use itself reach the actions
		// (Ctrl+S still saves; Ctrl+C copies the text, not the selected files)
		if (ImGui::GetIO().WantTextInput && (!(modifiers & KeyModifiers::Ctrl) || IsTextEditingKey(key))) return false;
		// A point of a curve, or the drawing of one, before the entity
		if (m_Scenes.IsEditing() && modifiers == 0 && (m_ViewportPanel.IsViewportHovered() || m_ViewportPanel.IsViewportFocused())) {
			CurveTool& curve = m_ViewportPanel.GetCurveTool();
			if ((key == Key::Delete || key == Key::X) && curve.OnDelete()) return true;
			if ((key == Key::Enter || key == Key::Escape) && (curve.OnFinish() || m_ViewportPanel.GetDecalTool().OnFinish() || m_ViewportPanel.GetCableTool().OnFinish())) return true;
		}
		InputManager::Get().OnKeyPressed(key, modifiers);
		return false;
	}

	bool EditorLayer::OnKeyReleased(KeyReleasedEvent& e) {
		InputManager::Get().OnKeyReleased(e.GetKeyCode(), HeldModifiers());
		return false;
	}

	// The window's X: closed here, now or once the unsaved changes are answered
	bool EditorLayer::OnWindowClose(WindowCloseEvent& e) {
		if (m_SceneDialog.IsOpen()) return true;   // one question at a time: two modals would close each other
		m_Unsaved.Guard([] { Application::Get().Close(); });
		return true;
	}

	bool EditorLayer::OnMouseButtonPressed(MouseButtonPressedEvent& e) {
		// Right button held: flying the camera, not selecting
		if (m_EditorCamera.IsFlyCameraActive()) return false;

		if (m_Scenes.IsPlaying()) {
			if (Input::IsCursorLocked()) return false;
			// Escape gave the mouse back: a click on the viewport returns it to the game
			if (m_MouseReleased && m_ViewportPanel.IsViewportHovered() && !UISystem::IsPointerOverUI()) {
				m_MouseReleased = false;
				Input::SetCursorLocked(true);
				return false;
			}
		}

		// Click selection, unless a viewport tool, an overlay or the game interface takes the click
		// (in Sculpt mode the left button sculpts)
		if (e.GetMouseButton() == Mouse::ButtonLeft && m_ViewportPanel.IsViewportHovered() && SculptSession::Get().GetMode() == InteractionMode::Object &&
			!m_ViewportPanel.IsTransforming() && !m_ViewportPanel.IsOverUI() &&
			!(m_Scenes.IsPlaying() && UISystem::IsPointerOverUI()))
		{
			const uint8_t modifiers = HeldModifiers();
			m_Selection.Click(m_HoveredEntity, (modifiers & KeyModifiers::Shift) != 0, (modifiers & KeyModifiers::Ctrl) != 0);
		}
		return false;
	}

	// ============================================================================
	// REACTIONS
	// ============================================================================

	void EditorLayer::SetSceneContext(const Ref<Scene>& scene) {
		m_Selection.Clear();
		m_EntityOperations.SetContext(scene);
		m_SceneHierarchyPanel.SetContext(scene);
		m_PropertiesPanel.SetContext(scene);
		m_ViewportPanel.SetScene(scene);
	}

	void EditorLayer::OnProjectLoaded(const Ref<Project>& project) {
		m_ProjectLauncher.AddRecentProject(project->GetProjectPath());
		m_ProjectLauncher.Close();
		m_ThumbnailCapture.RequestIn(120);   // once the start scene has rendered

		m_ContentBrowserPanel.SetRootDirectory(project->GetAssetDirectory());
		m_EntityOperations.ClearClipboard();   // its assets are of the other project
		m_ViewportPanel.GetScatter().Open(project->GetProjectDirectory());
		m_EntityOperations.SetPrefabsDirectory(project->GetAssetDirectory() / "Prefabs");
		m_ConsolePanel.SetProjectDirectory(project->GetProjectDirectory());
		m_ProjectAutosave.Reset();   // its options were applied while it loaded

		std::filesystem::path startScene = m_Projects.TakeSceneToShow();
		if (startScene.empty()) startScene = project->GetConfig().StartScene;
		const std::filesystem::path startScenePath = startScene.empty() ? std::filesystem::path() : project->GetAssetFileSystemPath(startScene);
		ShowProjectName();
		auto opened = [this, startScenePath](bool found) {
			if (!found) {
				if (!startScenePath.empty()) LNX_LOG_WARN("Start scene not found: {0}", startScenePath.string());
				m_Scenes.New();
			}
			// Relaunched by a graphics API switch: scene, camera, selection and window come back
			m_APISwitch.RestoreOnce();
			m_Unsaved.OnProjectLoaded();
		};
		if (startScenePath.empty()) opened(false);
		else if (!m_Projects.Present) opened(m_Scenes.Open(startScenePath));
		else {
			m_Scenes.New();   // what is open is of another project
			m_Loading.OpenScene(startScenePath, opened);
		}
	}

	void EditorLayer::OpenMaterialNodes(const Ref<MaterialAsset>& material) {
		if (!material) return;
		if (auto project = ProjectManager::GetActiveProject()) m_MaterialGraphPanel.SetProjectAssets(project->GetAssetDirectory());
		m_MaterialGraphPanel.Open(material);
	}

	void EditorLayer::FocusSelectedEntity() {
		if (m_Scenes.Active()) ViewportNavigation::Frame(m_EditorCamera, *m_Scenes.Active(), m_Selection.GetActive());
	}

	void EditorLayer::CaptureProjectThumbnail() {
		auto project = ProjectManager::GetActiveProject();
		if (!project || !m_Scenes.Active() || !m_Scenes.IsEditing()) return;
		ProjectThumbnailCapture::Capture(project->GetProjectDirectory(), *m_Scenes.Active(), m_CameraPreview, *m_Framebuffer, m_EditorCamera);
	}

	void EditorLayer::ShowSceneName() {
		const std::filesystem::path& path = m_Scenes.Path();
		std::string name = path.empty() ? "Untitled" : path.stem().string();
		if (m_Scenes.IsModified()) name += " *";
		m_MenuBarPanel.SetSceneName(name);
	}

	void EditorLayer::SaveAll() {
		m_Projects.Save();
		m_Unsaved.SaveAll();
	}

	// The relaunched editor gets the scene as it is: saved, or back to its file (Don't save)
	void EditorLayer::SwitchGraphicsAPI(bool vulkan) {
		m_Unsaved.Guard([this, vulkan] {
			if (m_Scenes.IsModified()) {
				const std::filesystem::path path = m_Scenes.Path();
				if (path.empty() || !m_Scenes.Open(path)) m_Scenes.New();
			}
			m_APISwitch.Switch(vulkan);
		}, [] { RHI::SetPreferredAPI(RHI::GetCurrentAPI()); });
	}

	void EditorLayer::ShowProjectName() {
		auto project = ProjectManager::GetActiveProject();
		m_MenuBarPanel.SetProjectName(project ? project->GetName() : "No Project");
	}

}
