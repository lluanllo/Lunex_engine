#include "EditorLayer.h"
#include "Editor/Project/ProjectThumbnailCapture.h"
#include "Editor/Session/EditorSessionState.h"
#include "UndoHistory.h"
#include "Scene/SaveGame.h"
#include "Scene/Systems/UISystem.h"
#include "imgui.h"
#include "Core/FrameProfiler.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Scene/SceneSerializer.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Project/ProjectSerializer.h"

#include "Utils/PlatformUtils.h"
#include "../UI/Lunexi/Theme.h"
#include "Renderer/Pipeline/RenderPipeline.h"


#include "Math/Math.h"

// ✅ Input System
#include "Input/InputManager.h"

// ✅ MeshAsset System (Unified Assets)
#include "Assets/Mesh/MeshAsset.h"
#include "Assets/Mesh/MeshImporter.h"
#include "Asset/Prefab.h"

// ✅ AssetDatabase (Unified Assets)
#include "Assets/Core/AssetDatabase.h"

// ✅ Skybox Renderer for camera preview
#include "Renderer/SkyboxRenderer.h"

// ✅ Outline Renderer for selection outlines and collider visualization
#include "Renderer/Outline/OutlineRenderer.h"

#include "RHI/RHI.h"

// ✅ Deferred Renderer
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

// ✅ SceneRenderSystem for post-lighting overlays
#include "Scene/Systems/SceneRenderSystem.h"

namespace Lunex {
	extern const std::filesystem::path g_AssetPath;

	EditorLayer::EditorLayer()
		: Layer("EditorLayer"), m_CameraController(1280.0f / 720.0f), m_SquareColor({ 0.2f, 0.3f, 0.8f, 1.0f }),
		m_SceneHierarchyPanel(m_Selection, m_EntityOperations), m_ViewportPanel(m_Selection, m_EntityOperations)
	{
		// Inicializar m_ViewportBounds para evitar C26495
		m_ViewportBounds[0] = { 0.0f, 0.0f };
		m_ViewportBounds[1] = { 0.0f, 0.0f };
	}

	void EditorLayer::OnAttach() {
		LNX_PROFILE_FUNCTION();
		
		// ========================================
		// INITIALIZE JOB SYSTEM
		// ========================================
		JobSystemConfig jobConfig;
		jobConfig.NumWorkers = std::thread::hardware_concurrency() - 1; // Reserve 1 for main thread
		jobConfig.NumIOWorkers = 2;
		jobConfig.EnableWorkStealing = true;
		jobConfig.EnableProfiling = true;
		JobSystem::Init(jobConfig);
		LNX_LOG_INFO("JobSystem initialized with {0} workers", jobConfig.NumWorkers);
		
		// ✅ NEW: Initialize Input System
		InputManager::Get().Initialize();
		RegisterEditorActions();
		
		// Cargar iconos de toolbar con logs de depuración
		LNX_LOG_INFO("Loading toolbar icons...");

		m_IconPlay = Texture2D::Create("Resources/Icons/PlayStopButtons/PlayButtonIcon.png");
		if (!m_IconPlay) {
			LNX_LOG_WARN("Failed to load PlayButtonIcon.png - using fallback");
		}
		else {
			LNX_LOG_INFO("✓ PlayButtonIcon loaded successfully");
		}

		m_IconSimulate = Texture2D::Create("Resources/Icons/PlayStopButtons/SimulateButtonIcon.png");
		if (!m_IconSimulate) {
			LNX_LOG_WARN("Failed to load SimulateButtonIcon.png - using fallback");
		}
		else {
			LNX_LOG_INFO("✓ SimulateButtonIcon loaded successfully");
		}

		m_IconStop = Texture2D::Create("Resources/Icons/PlayStopButtons/StopButtonIcon.png");
		if (!m_IconStop) {
			LNX_LOG_WARN("Failed to load StopButtonIcon.png - using fallback");
		}
		else {
			LNX_LOG_INFO("✓ StopButtonIcon loaded successfully");
		}

		// Configure toolbar panel
		m_ToolbarPanel.SetPlayIcon(m_IconPlay);
		m_ToolbarPanel.SetSimulateIcon(m_IconSimulate);
		m_ToolbarPanel.SetStopIcon(m_IconStop);
		m_ToolbarPanel.SetOnPlayCallback([this]() { OnScenePlay(); });
		m_ToolbarPanel.SetOnSimulateCallback([this]() { OnSceneSimulate(); });
		m_ToolbarPanel.SetOnStopCallback([this]() { OnSceneStop(); });

		LNX_LOG_INFO("Toolbar configured with icons: Play={0}, Simulate={1}, Stop={2}",
			m_IconPlay ? "OK" : "NULL",
			m_IconSimulate ? "OK" : "NULL",
			m_IconStop ? "OK" : "NULL");
		
		// ========================================
		// LOAD GIZMO SETTINGS ICONS
		// ========================================
		LNX_LOG_INFO("Loading gizmo settings icons...");
		
		// Pivot Point Icons
		Ref<Texture2D> iconMedianPoint = Texture2D::Create("Resources/Icons/GizmoSettings/MedianPointIcon.png");
		if (iconMedianPoint) {
			m_GizmoSettingsPanel.SetMedianPointIcon(iconMedianPoint);
			LNX_LOG_INFO("✓ MedianPointIcon loaded successfully");
		} else {
			LNX_LOG_WARN("Failed to load MedianPointIcon.png - using fallback emoji");
		}
		
		Ref<Texture2D> iconActiveElement = Texture2D::Create("Resources/Icons/GizmoSettings/ActiveElementIcon.png");
		if (iconActiveElement) {
			m_GizmoSettingsPanel.SetActiveElementIcon(iconActiveElement);
			LNX_LOG_INFO("✓ ActiveElementIcon loaded successfully");
		} else {
			LNX_LOG_WARN("Failed to load ActiveElementIcon.png - using fallback emoji");
		}
		
		Ref<Texture2D> iconIndividualOrigins = Texture2D::Create("Resources/Icons/GizmoSettings/IndividualOriginsIcon.png");
		if (iconIndividualOrigins) {
			m_GizmoSettingsPanel.SetIndividualOriginsIcon(iconIndividualOrigins);
			LNX_LOG_INFO("✓ IndividualOriginsIcon loaded successfully");
		} else {
			LNX_LOG_WARN("Failed to load IndividualOriginsIcon.png - using fallback emoji");
		}
		
		Ref<Texture2D> iconBoundingBox = Texture2D::Create("Resources/Icons/GizmoSettings/BoundingBoxIcon.png");
		if (iconBoundingBox) {
			m_GizmoSettingsPanel.SetBoundingBoxIcon(iconBoundingBox);
			LNX_LOG_INFO("✓ BoundingBoxIcon loaded successfully");
		} else {
			LNX_LOG_WARN("Failed to load BoundingBoxIcon.png - using fallback emoji");
		}
		
		// Orientation Icons
		Ref<Texture2D> iconGlobal = Texture2D::Create("Resources/Icons/GizmoSettings/GlobalOrientationIcon.png");
		if (iconGlobal) {
			m_GizmoSettingsPanel.SetGlobalIcon(iconGlobal);
			LNX_LOG_INFO("✓ GlobalOrientationIcon loaded successfully");
		} else {
			LNX_LOG_WARN("Failed to load GlobalOrientationIcon.png - using fallback emoji");
		}
		
		Ref<Texture2D> iconLocal = Texture2D::Create("Resources/Icons/GizmoSettings/LocalOrientationIcon.png");
		if (iconLocal) {
			m_GizmoSettingsPanel.SetLocalIcon(iconLocal);
			LNX_LOG_INFO("✓ LocalOrientationIcon loaded successfully");
		} else {
			LNX_LOG_WARN("Failed to load LocalOrientationIcon.png - using fallback emoji");
		}
		
		// Configure viewport panel
		m_ViewportPanel.SetOnSceneDropCallback([this](const std::filesystem::path& path) {
			OpenScene(path);
			});
		
		// ========================================
		// MESH IMPORT CALLBACKS
		// ========================================
		m_ViewportPanel.SetOnModelDropCallback([this](const std::filesystem::path& path) {
			OnModelDropped(path);
		});
		
		m_ViewportPanel.SetOnMeshAssetDropCallback([this](const std::filesystem::path& path) {
			OnMeshAssetDropped(path);
		});
		
		m_ViewportPanel.SetOnPrefabDropCallback([this](const std::filesystem::path& path) {
			OnPrefabDropped(path);
		});
		m_ViewportPanel.SetOnFocusCallback([this]() { FocusSelectedEntity(); });
		
		m_MeshImportModal.SetOnImportCallback([this](Ref<MeshAsset> asset) {
			OnMeshImported(asset);
		});
		
		LNX_LOG_INFO("✅ MeshAsset and Prefab import system configured");

		// Configure menu bar panel
		m_MenuBarPanel.SetOnNewProjectCallback([this]() { NewProject(); });
		m_MenuBarPanel.SetOnOpenProjectCallback([this]() { OpenProject(); });
		m_MenuBarPanel.SetOnSaveProjectCallback([this]() { SaveProject(); });
		m_MenuBarPanel.SetOnSaveProjectAsCallback([this]() { SaveProjectAs(); });
		
		m_MenuBarPanel.SetOnNewSceneCallback([this]() { NewScene(); });
		m_MenuBarPanel.SetOnOpenSceneCallback([this]() { OpenScene(); });
		m_MenuBarPanel.SetOnSaveSceneCallback([this]() { SaveScene(); });
		m_MenuBarPanel.SetOnSaveSceneAsCallback([this]() { SaveSceneAs(); });
		
		m_MenuBarPanel.SetOnExitCallback([this]() { Application::Get().Close(); });
		
		m_MenuBarPanel.SetOnOpenInputSettingsCallback([this]() { m_InputSettingsPanel.Open(); });
		m_MenuBarPanel.SetOnOpenJobSystemPanelCallback([this]() { m_JobSystemPanel.Toggle(); });
		m_MenuBarPanel.SetOnOpenAnimationEditorCallback([this]() { m_AnimationEditorPanel.Toggle(); });
		m_ContentBrowserPanel.SetOnAnimationOpenCallback([this](const std::filesystem::path& path) {
			Entity selected = m_Selection.GetActive();
			if (selected) m_AnimationEditorPanel.SetSelectedEntity(selected);
			m_AnimationEditorPanel.OpenAsset(path);
		});
m_MenuBarPanel.SetOnOpenOutlinePreferencesCallback([this]() { m_OutlinePreferencesPanel.Toggle(); });

		// ✅ Outline Preferences autosave: save to project on every change
		m_OutlinePreferencesPanel.SetOnChangedCallback([this]() {
			auto project = ProjectManager::GetActiveProject();
			if (!project) return;
			auto projectPath = project->GetProjectPath();
			if (projectPath.empty()) return;
			
			m_OutlinePreferencesPanel.SaveToConfig(project->GetConfig().OutlinePreferences);
			ProjectManager::SaveActive(projectPath);
		});
		
		m_MenuBarPanel.OnUndo = [] { UndoHistory::Get().Undo(); };
		m_MenuBarPanel.OnRedo = [] { UndoHistory::Get().Redo(); };
		m_MenuBarPanel.CanUndo = [this] { return m_SceneState == SceneState::Edit && UndoHistory::Get().CanUndo(); };
		m_MenuBarPanel.CanRedo = [this] { return m_SceneState == SceneState::Edit && UndoHistory::Get().CanRedo(); };
		m_MenuBarPanel.OnOpenHistory = [this] { m_ShowHistory = true; };
		m_MenuBarPanel.OnOpenVersionControl = [this] {
			auto project = ProjectManager::GetActiveProject();
			if (!project) { m_ConsolePanel.AddLog("Open a project first", LogLevel::Warning, "Project"); return; }
			CaptureProjectThumbnail();   // the cover of the next commit
			m_ProjectLauncher.OpenVersionControl(project->GetProjectPath(), "Commits take what is saved: Ctrl+S first");
		};
		m_MenuBarPanel.OnOpenAudio = [this] { m_AudioMixerPanel.Toggle(); };
		// Undone render settings are saved to the project like any other change
		UndoHistory::Get().OnSettingsRestored = [this] {
			auto project = ProjectManager::GetActiveProject();
			if (!project || project->GetProjectPath().empty()) return;
			m_SettingsPanel.SavePostProcessToConfig(project->GetConfig().PostProcessPreferences);
			ProjectManager::SaveActive(project->GetProjectPath());
		};
		m_SettingsPanel.SetOnGraphicsAPISwitch([this](bool vulkan) { SwitchGraphicsAPI(vulkan); });

		// ✅ Post-Processing autosave: save to project on every change
		m_SettingsPanel.SetOnPostProcessChangedCallback([this]() {
			auto project = ProjectManager::GetActiveProject();
			if (!project) return;
			auto projectPath = project->GetProjectPath();
			if (projectPath.empty()) return;
			
			m_SettingsPanel.SavePostProcessToConfig(project->GetConfig().PostProcessPreferences);
			ProjectManager::SaveActive(projectPath);
		});
		
		// ========================================
		// MATERIAL EDITOR PANEL CALLBACKS
		// ========================================
		
		// 1. Content Browser -> Material Editor (double-click .umat files)
		m_ContentBrowserPanel.SetOnMaterialOpenCallback([this](const std::filesystem::path& path) {
			if (auto material = MaterialRegistry::Get().LoadMaterial(path)) OpenMaterialNodes(material);
		});
		
		// 2. Properties Panel -> Material Editor (Edit Material button)
		m_PropertiesPanel.SetOnMaterialEditCallback([this](Ref<MaterialAsset> asset) {
			OpenMaterialNodes(asset);
		});
		
		// 3. Material Editor / Node Editor -> Content Browser & Properties Panel (hot reload when saved)
		auto onMaterialSaved = [this](const std::filesystem::path& path) {
			// Invalidate Content Browser thumbnail (memory cache)
			m_ContentBrowserPanel.InvalidateMaterialThumbnail(path);
			
			// ✅ Invalidate disk cache so thumbnail is regenerated
			m_ContentBrowserPanel.InvalidateThumbnailDiskCache(path);
			LNX_LOG_INFO("Hot reload: Material thumbnails invalidated for {0}", path.filename().string());
		};
		m_MaterialGraphPanel.SetOnSavedCallback(onMaterialSaved);
		
		LNX_LOG_INFO("✅ Material Editor Panel callbacks configured");


		Lunex::FramebufferSpecification fbSpec;
		fbSpec.Attachments = { FramebufferTextureFormat::RGBA16F, FramebufferTextureFormat::RED_INTEGER, FramebufferTextureFormat::Depth };
		fbSpec.Width = 1280;
		fbSpec.Height = 720;
		m_Framebuffer = Framebuffer::Create(fbSpec);

		m_CameraPreview.Init();

		// Create initial project
		ProjectManager::New();

		m_EditorScene = CreateRef<Scene>();
		m_ActiveScene = m_EditorScene;
		SetSceneContext(m_ActiveScene);

		// Start above the ground looking at the origin (it used to start at (0,0,0), inside
		// whatever sits at the origin and with the grid edge-on)
		m_EditorCamera.SetPosition(glm::vec3(4.0f, 3.0f, 6.0f));
		m_EditorCamera.LookAt(glm::vec3(0.0f, 0.75f, 0.0f));

		// Cargar escena inicialsi se proporcionó en los argumentos
		if (!m_InitialScenePath.empty()) {
			SceneSerializer serializer(m_ActiveScene);
			serializer.Deserialize(m_InitialScenePath);
		}

		Renderer2D::SetLineWidth(4.0f);

		// ========================================
		// INITIALIZE OUTLINE RENDERER
		// ========================================
		OutlineRenderer::Get().Initialize(1280, 720);
		LNX_LOG_INFO("✅ OutlineRenderer initialized");

		// Register custom console commands
		m_ConsolePanel.RegisterCommand("load_scene", "Load a scene file", "load_scene <path>",
			[this](const std::vector<std::string>& args) {
				if (args.empty()) {
					m_ConsolePanel.AddLog("Usage: load_scene <path>", LogLevel::Warning, "Scene");
					return;
				}
				OpenScene(args[0]);
				m_ConsolePanel.AddLog("Scene loaded: " + args[0], LogLevel::Info, "Scene");
			});

		m_ConsolePanel.RegisterCommand("save_scene", "Save the current scene", "save_scene [path]",
			[this](const std::vector<std::string>& args) {
				if (args.empty()) {
					SaveScene();
				}
				else {
					SerializeScene(m_ActiveScene, args[0]);
				}
				m_ConsolePanel.AddLog("Scene saved successfully", LogLevel::Info, "Scene");
			});

		m_ConsolePanel.RegisterCommand("new_scene", "Create a new empty scene", "new_scene",
			[this](const std::vector<std::string>& args) {
				NewScene();
				m_ConsolePanel.AddLog("New scene created", LogLevel::Info, "Scene");
			});

		// Project commands
		m_ConsolePanel.RegisterCommand("new_project", "Create a new project", "new_project",
			[this](const std::vector<std::string>& args) {
				NewProject();
				m_ConsolePanel.AddLog("New project created", LogLevel::Info, "Project");
			});

		m_ConsolePanel.RegisterCommand("save_project", "Save the current project", "save_project",
			[this](const std::vector<std::string>& args) {
				SaveProject();
			});

		m_ConsolePanel.RegisterCommand("play", "Start playing the scene", "play",
			[this](const std::vector<std::string>& args) {
				OnScenePlay();
				m_ConsolePanel.AddLog("Playing scene...", LogLevel::Info, "Runtime");
			});

		m_ConsolePanel.RegisterCommand("stop", "Stop playing the scene", "stop",
			[this](const std::vector<std::string>& args) {
				OnSceneStop();
				m_ConsolePanel.AddLog("Scene stopped", LogLevel::Info, "Runtime");
			});

		m_ConsolePanel.RegisterCommand("list_entities", "List all entities in the scene", "list_entities",
			[this](const std::vector<std::string>& args) {
				m_ConsolePanel.AddLog("Entities in scene:", LogLevel::Info, "Scene");
				auto view = m_ActiveScene->GetAllEntitiesWith<TagComponent>();
				int count = 0;
				for (auto entity : view) {
					Entity e = { entity, m_ActiveScene.get() };
					auto& tag = e.GetComponent<TagComponent>().Tag;
					m_ConsolePanel.AddLog("  - " + tag, LogLevel::Info, "Scene");
					count++;
				}
				m_ConsolePanel.AddLog("Total: " + std::to_string(count) + " entities", LogLevel::Info, "Scene");
			});

		m_ConsolePanel.RegisterCommand("fps", "Show current FPS", "fps",
			[this](const std::vector<std::string>& args) {
				auto stats = Renderer2D::GetStats();
				m_ConsolePanel.AddLog("FPS: " + std::to_string(1.0f / ImGui::GetIO().DeltaTime), LogLevel::Info, "Performance");
				m_ConsolePanel.AddLog("Draw Calls: " + std::to_string(stats.DrawCalls), LogLevel::Info, "Performance");
			});
		
		// ✅ NEW: AssetDatabase commands
		m_ConsolePanel.RegisterCommand("refresh_assets", "Refresh the asset database", "refresh_assets",
			[this](const std::vector<std::string>& args) {
				auto project = ProjectManager::GetActiveProject();
				if (!project) {
					m_ConsolePanel.AddLog("No active project", LogLevel::Warning, "Assets");
					return;
				}
				
				m_ConsolePanel.AddLog("Refreshing AssetDatabase...", LogLevel::Info, "Assets");
				ProjectManager::RefreshAssetDatabase();
				
				auto& db = ProjectManager::GetAssetDatabase();
				m_ConsolePanel.AddLog("AssetDatabase refreshed: " + std::to_string(db.GetAssetCount()) + " assets", LogLevel::Info, "Assets");
			});
		
		m_ConsolePanel.RegisterCommand("list_assets", "List all assets in the database", "list_assets [type]",
			[this](const std::vector<std::string>& args) {
				auto project = ProjectManager::GetActiveProject();
				if (!project) {
					m_ConsolePanel.AddLog("No active project", LogLevel::Warning, "Assets");
					return;
				}
				
				auto& db = ProjectManager::GetAssetDatabase();
				const auto& assets = db.GetAllAssets();
				
				if (assets.empty()) {
					m_ConsolePanel.AddLog("No assets found in database", LogLevel::Info, "Assets");
					return;
				}
				
				m_ConsolePanel.AddLog("Assets in database:", LogLevel::Info, "Assets");
				
				// Filter by type if specified
				std::string typeFilter = "";
				if (!args.empty()) {
					typeFilter = args[0];
					std::transform(typeFilter.begin(), typeFilter.end(), typeFilter.begin(), ::tolower);
				}
				
				int count = 0;
				for (const auto& [id, entry] : assets) {
					// Apply filter if specified
					if (!typeFilter.empty()) {
						std::string typeName = AssetTypeToString(entry.Type);
						std::string lowerTypeName = typeName;
						std::transform(lowerTypeName.begin(), lowerTypeName.end(), lowerTypeName.begin(), ::tolower);
						
						if (lowerTypeName.find(typeFilter) == std::string::npos) {
							continue;
						}
					}
					
					std::string msg = "  [" + std::string(AssetTypeToString(entry.Type)) + "] " + entry.Name;
					m_ConsolePanel.AddLog(msg, LogLevel::Info, "Assets");
					count++;
				}
				
				m_ConsolePanel.AddLog("Total: " + std::to_string(count) + " assets", LogLevel::Info, "Assets");
			});

		m_ConsolePanel.AddLog("Lunex Editor initialized", LogLevel::Info, "System");
		m_ConsolePanel.AddLog("Welcome! Type 'help' to see available commands", LogLevel::Info, "System");

		// ========================================
		// PROJECT LAUNCHER (startup project browser)
		// ========================================
		if (m_Benchmark.Load()) {
			m_Benchmark.OnOpenScene = [this](const std::filesystem::path& path) { OpenScene(path); };
			m_Benchmark.OnPlay = [this] { OnScenePlay(); };
			m_Benchmark.OnStop = [this] { if (m_SceneState != SceneState::Edit) OnSceneStop(); };
			m_Benchmark.OnFinished = [] { Application::Get().Close(); };
		}
		if (m_Soak.Load()) {
			m_Soak.OnOpenScene = [this](const std::filesystem::path& path) { OpenScene(path); };
			m_Soak.OnPlay = [this] { OnScenePlay(); };
			m_Soak.OnStop = [this] { if (m_SceneState != SceneState::Edit) OnSceneStop(); };
			m_Soak.OnFinished = [] { Application::Get().Close(); };
		}
		m_ProjectLauncher.SetOnOpenProject([this](const std::filesystem::path& path) { OpenProject(path); });
		m_ProjectLauncher.SetOnBrowseProject([this]() { OpenProject(); });
		m_ProjectLauncher.SetOnCreateProject([this](const std::string& name, const std::filesystem::path& location) {
			CreateProjectWithDialog(name, location);
		});
		// An empty in-memory project always exists, so show the launcher unless the
		// editor was started with a scene to open (command-line argument)
		if (m_InitialScenePath.empty()) {
			m_ProjectLauncher.Open();
		}

		UI_UpdateWindowTitle();
	}

	void EditorLayer::OnDetach() {
		LNX_PROFILE_FUNCTION();
		
		// ========================================
		// SHUTDOWN OUTLINE RENDERER
		// ========================================
		OutlineRenderer::Get().Shutdown();
		
		// ========================================
		// SHUTDOWN JOB SYSTEM
		// ========================================
		JobSystem::Get().WaitForAllJobs();
		JobSystem::Shutdown();
		LNX_LOG_INFO("JobSystem shut down");
		
		// ✅ NEW: Shutdown Input System
		InputManager::Get().Shutdown();
	}
	
	// ========================================
	// REGISTER EDITOR ACTIONS
	// ========================================
	
	void EditorLayer::RegisterEditorActions() {
		LNX_LOG_INFO("Registering editor actions...");
		
		auto& registry = ActionRegistry::Get();
		
		// ========================================
		// PROJECT OPERATIONS (Ctrl+Shift+N/O/S)
		// ========================================
		registry.Register("Editor.NewProject", CreateRef<FunctionAction>(
			"Editor.NewProject", ActionContext::Pressed,
			[this](const ActionState&) { NewProject(); },
			"Create new project", true
		));
		
		registry.Register("Editor.OpenProject", CreateRef<FunctionAction>(
			"Editor.OpenProject", ActionContext::Pressed,
			[this](const ActionState&) { OpenProject(); },
			"Open project", true
		));
		
		registry.Register("Editor.SaveProject", CreateRef<FunctionAction>(
			"Editor.SaveProject", ActionContext::Pressed,
			[this](const ActionState&) { SaveProject(); },
			"Save project", true
		));
		
		// ========================================
		// SCENE OPERATIONS (Ctrl+S/O/N/P)
		// ========================================
		registry.Register("Editor.SaveScene", CreateRef<FunctionAction>(
			"Editor.SaveScene", ActionContext::Pressed,
			[this](const ActionState&) { SaveScene(); },
			"Save current scene", true
		));
		
		registry.Register("Editor.OpenScene", CreateRef<FunctionAction>(
			"Editor.OpenScene", ActionContext::Pressed,
			[this](const ActionState&) { OpenScene(); },
			"Open scene", true
		));
		
		registry.Register("Editor.NewScene", CreateRef<FunctionAction>(
			"Editor.NewScene", ActionContext::Pressed,
			[this](const ActionState&) { NewScene(); },
			"Create new scene", true
		));
		
		registry.Register("Editor.PlayScene", CreateRef<FunctionAction>(
			"Editor.PlayScene", ActionContext::Pressed,
			[this](const ActionState&) { 
				if (m_SceneState == SceneState::Edit || m_SceneState == SceneState::Simulate) {
					OnScenePlay();
				} else if (m_SceneState == SceneState::Play) {
					OnSceneStop();
				}
			},
			"Play/Stop scene", true
		));
		
		// ========================================
		// ENTITY OPERATIONS (Global - SceneHierarchy)
		// ========================================
		registry.Register("Editor.DuplicateEntity", CreateRef<FunctionAction>(
			"Editor.DuplicateEntity", ActionContext::Pressed,
			[this](const ActionState&) { 
				if (m_SceneState != SceneState::Edit) return;
				m_EntityOperations.DuplicateSelection();
			},
			"Duplicate selected entity/item", true
		));
		
		registry.Register("Editor.SelectAll", CreateRef<FunctionAction>(
			"Editor.SelectAll", ActionContext::Pressed,
			[this](const ActionState&) {
				// Detectar qué panel está enfocado (Hierarchy tiene prioridad)
				if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
					// TODO: Mejorar detección de panel enfocado
					m_EntityOperations.SelectAll();
				}
			},
			"Select all items in focused panel", true
		));
		
		registry.Register("Editor.DeleteSelected", CreateRef<FunctionAction>(
			"Editor.DeleteSelected", ActionContext::Pressed,
			[this](const ActionState&) {
				if (m_SceneState != SceneState::Edit) return;
				
				// ========================================
				// CONTEXT-AWARE DELETE (Smart detection)
				// ========================================
				// Check which panel is focused and delete accordingly
				
				// Get focused window name
				ImGuiWindow* window = ImGui::GetCurrentContext()->NavWindow;
				const char* focusedWindow = window ? window->Name : nullptr;
				
				// Priority 1: Content Browser (if has selection and is focused)
				if (focusedWindow && 
					strcmp(focusedWindow, "Content Browser") == 0) {
					// Content Browser is focused - delete files/folders
					m_ContentBrowserPanel.DeleteSelectedItems();
					LNX_LOG_INFO("Context-aware delete: Content Browser items");
					return;
				}
				
				// Priority 2: Scene Hierarchy (if has selection and is focused)
				if (focusedWindow && 
					(strcmp(focusedWindow, "Scene Hierarchy") == 0)) {
					// Scene Hierarchy is focused - delete entities
					m_EntityOperations.DeleteSelection();
					LNX_LOG_INFO("Context-aware delete: Scene entities");
					return;
				}
				
				// Priority 3: If Content Browser has selections (fallback)
				if (m_ContentBrowserPanel.HasSelection()) {
					m_ContentBrowserPanel.DeleteSelectedItems();
					LNX_LOG_INFO("Context-aware delete: Content Browser items (fallback)");
					return;
				}
				
				// Priority 4: If Scene Hierarchy has selections (fallback)
				if (!m_Selection.IsEmpty()) {
					m_EntityOperations.DeleteSelection();
					LNX_LOG_INFO("Context-aware delete: Scene entities (fallback)");
					return;
				}
				
				// No selections in either panel
				LNX_LOG_WARN("Delete pressed but no items selected in any panel");
			},
			"Delete selected items (context-aware)", true
		));
		
		registry.Register("Editor.RenameSelected", CreateRef<FunctionAction>(
			"Editor.RenameSelected", ActionContext::Pressed,
			[this](const ActionState&) {
				m_SceneHierarchyPanel.RenameSelectedEntity();
			},
			"Rename selected item", true
		));
		
		registry.Register("Editor.ClearSelection", CreateRef<FunctionAction>(
			"Editor.ClearSelection", ActionContext::Pressed,
			[this](const ActionState&) {
				m_Selection.Clear();
				m_ContentBrowserPanel.ClearSelection();
			},
			"Clear selection in all panels", true
		));
		
		// ========================================
		// CLIPBOARD OPERATIONS (Global - ContentBrowser)
		// ========================================
		registry.Register("Editor.Copy", CreateRef<FunctionAction>(
			"Editor.Copy", ActionContext::Pressed,
			[this](const ActionState&) {
				m_ContentBrowserPanel.CopySelectedItems();
			},
			"Copy selected items", true
		));
		
		registry.Register("Editor.Cut", CreateRef<FunctionAction>(
			"Editor.Cut", ActionContext::Pressed,
			[this](const ActionState&) {
				m_ContentBrowserPanel.CutSelectedItems();
			},
			"Cut selected items", true
		));
		
		registry.Register("Editor.Paste", CreateRef<FunctionAction>(
			"Editor.Paste", ActionContext::Pressed,
			[this](const ActionState&) {
				m_ContentBrowserPanel.PasteItems();
			},
			"Paste items", true
		));
		
		// ========================================
		// NAVIGATION (Content Browser)
		// ========================================
		registry.Register("Editor.NavigateBack", CreateRef<FunctionAction>(
			"Editor.NavigateBack", ActionContext::Pressed,
			[this](const ActionState&) {
				m_ContentBrowserPanel.NavigateBack();
			},
			"Navigate back in Content Browser", true
		));
		
		registry.Register("Editor.NavigateForward", CreateRef<FunctionAction>(
			"Editor.NavigateForward", ActionContext::Pressed,
			[this](const ActionState&) {
				m_ContentBrowserPanel.NavigateForward();
			},
			"Navigate forward in Content Browser", true
		));
		
		registry.Register("Editor.NavigateUp", CreateRef<FunctionAction>(
			"Editor.NavigateUp", ActionContext::Pressed,
			[this](const ActionState&) {
				m_ContentBrowserPanel.NavigateUp();
			},
			"Navigate to parent directory", true
		));
		
		// ========================================
		// GIZMO OPERATIONS
		// ========================================
		registry.Register("Gizmo.None", CreateRef<FunctionAction>(
			"Gizmo.None", ActionContext::Pressed,
			[this](const ActionState&) { if (!m_ViewportPanel.IsTransforming()) m_GizmoOperation = GizmoOperation::None; },
			"Deselect gizmo", false
		));
		
		registry.Register("Gizmo.Translate", CreateRef<FunctionAction>(
			"Gizmo.Translate", ActionContext::Pressed,
			[this](const ActionState&) { if (!m_ViewportPanel.IsTransforming()) m_GizmoOperation = GizmoOperation::Translate; },
			"Translate gizmo", false
		));
		
		registry.Register("Gizmo.Rotate", CreateRef<FunctionAction>(
			"Gizmo.Rotate", ActionContext::Pressed,
			[this](const ActionState&) { if (!m_ViewportPanel.IsTransforming()) m_GizmoOperation = GizmoOperation::Rotate; },
			"Rotate gizmo", false
		));
		
		registry.Register("Gizmo.Scale", CreateRef<FunctionAction>(
			"Gizmo.Scale", ActionContext::Pressed,
			[this](const ActionState&) { if (!m_ViewportPanel.IsTransforming()) m_GizmoOperation = GizmoOperation::Scale; },
			"Scale gizmo", false
		));
		
		RegisterViewportActions();

		// ========================================
		// DEBUG COMMANDS
		// ========================================
		registry.Register("Debug.ToggleStats", CreateRef<FunctionAction>(
			"Debug.ToggleStats", ActionContext::Pressed,
			[this](const ActionState&) { m_StatsPanel.Toggle(); },
			"Toggle stats panel"
		));
		
		registry.Register("Debug.ToggleColliders", CreateRef<FunctionAction>(
			"Debug.ToggleColliders", ActionContext::Pressed,
			[this](const ActionState&) { 
				// Toggle both 2D and 3D colliders
				bool current = m_SettingsPanel.GetShowPhysicsColliders();
				m_SettingsPanel.SetShowPhysicsColliders(!current);
				m_SettingsPanel.SetShowPhysics3DColliders(!current);
			},
			"Toggle collider visualization"
		));
		
		registry.Register("Debug.ToggleConsole", CreateRef<FunctionAction>(
			"Debug.ToggleConsole", ActionContext::Pressed,
			[this](const ActionState&) { m_ConsolePanel.Toggle(); },
			"Toggle console panel"
		));
		
		// ========================================
		// PREFERENCES
		// ========================================
		registry.Register("Preferences.InputSettings", CreateRef<FunctionAction>(
			"Preferences.InputSettings", ActionContext::Pressed,
			[this](const ActionState&) { m_InputSettingsPanel.Open(); },
			"Open input settings", true
		));
		
		LNX_LOG_INFO("✅ Registered {0} editor actions (100% complete!)", registry.GetActionCount());
	}

	void EditorLayer::OnUpdate(Lunex::Timestep ts) {
		LNX_PROFILE_FUNCTION();
		if (m_Soak.IsActive()) m_Soak.Update(ts, m_ActiveScene.get());
		ts = m_Benchmark.BeginFrame(ts);
		
		// ========================================
		// FLUSH MAIN-THREAD COMMANDS (Job System)
		// ========================================
		FrameProfiler::BeginFrame(ts.GetMilliseconds());
		JobSystem::Get().FlushMainThreadCommands(0);

		// Background compile of edited scripts (Edit mode only)
		if (m_SceneState == SceneState::Edit) m_ScriptCompiler.Update(ts, m_ActiveScene.get());

		// ✅ NEW: Update Input System
		InputManager::Get().Update(ts);

		// Get viewport size from ViewportPanel
		m_ViewportSize = m_ViewportPanel.GetViewportSize();
		const glm::vec2* viewportBounds = m_ViewportPanel.GetViewportBounds();
		m_ViewportBounds[0] = viewportBounds[0];
		m_ViewportBounds[1] = viewportBounds[1];

		// Resize
		if (FramebufferSpecification spec = m_Framebuffer->GetSpecification();
			m_ViewportSize.x > 0.0f && m_ViewportSize.y > 0.0f &&
			(spec.Width != m_ViewportSize.x || spec.Height != m_ViewportSize.y))
		{
			m_Framebuffer->Resize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
			m_CameraController.OnResize(m_ViewportSize.x, m_ViewportSize.y);

			m_EditorCamera.SetViewportSize(m_ViewportSize.x, m_ViewportSize.y);
			m_ActiveScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
			OutlineRenderer::Get().OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
			
			// Resize deferred rendering G-Buffer
			if (DeferredRenderer::IsEnabled()) {
				DeferredRenderer::OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
			}
		}

		// ========================================
		// MAIN VIEWPORT RENDERING
		// ========================================
		Renderer2D::ResetStats();
		Renderer3D::ResetStats();
		DeferredRenderer::ResetStats();

		// ✅ CRITICAL FIX: Bind framebuffer BEFORE rendering
		// NOTE: Shadow pass is now handled entirely inside SceneRenderSystem::RenderScene()
		// to avoid duplicate shadow rendering and GL state corruption.
		m_Framebuffer->Bind();

		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->SetViewport(0.0f, 0.0f, m_ViewportSize.x, m_ViewportSize.y);
			
			// ✅ FIX: Use SkyboxRenderer's background color when no HDRI is loaded
			if (!SkyboxRenderer::HasEnvironmentLoaded()) {
				glm::vec3 bgColor = SkyboxRenderer::GetBackgroundColor();
				cmdList->SetClearColor(glm::vec4(bgColor, 1.0f));
			} else {
				cmdList->SetClearColor({ 0.1f, 0.1f, 0.1f, 1 });
			}
			cmdList->Clear();
		}

		// Clear our entity ID attachment to -1
		m_Framebuffer->ClearAttachment(1, -1);

		const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
		if (vulkan) VulkanSceneRenderer::Get().Clear2D();   // 2D batches of this frame only
		switch (m_SceneState) {
			case SceneState::Edit:
			{
				if (m_ViewportPanel.IsViewportFocused())
					m_CameraController.OnUpdate(ts);
				
				m_EditorCamera.SetAllowFlyCamera(m_ViewportPanel.IsViewportHovered() && !m_ViewportPanel.IsTransforming());
				m_EditorCamera.OnUpdate(ts);
				
				m_AnimationEditorPanel.OnUpdate(ts.GetSeconds());   // pushes the edited pose before skinning
				{
					ProfileScope scope("Scene (systems + geometry)");
					m_ActiveScene->OnUpdateEditor(ts, m_EditorCamera);
				}

				// Execute deferred lighting pass into the scene framebuffer
				if (DeferredRenderer::IsEnabled() && !vulkan) {
					{ ProfileScope scope("Lighting", true); DeferredRenderer::ExecuteLightingPass(m_Framebuffer); }

					// Render skybox, grid, sprites AFTER lighting (affected by bloom)
					if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
						ProfileScope scope("Sky, sprites, particles", true);
						renderSystem->RenderPostLighting(m_EditorCamera);
					}

					// Post-processing (bloom + tone mapping) on complete scene
					{ ProfileScope scope("Post-processing", true); DeferredRenderer::ExecutePostProcessing(m_Framebuffer); }

					// Render billboards, gizmos, frustums AFTER post-processing (not affected by bloom)
					if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
						ProfileScope scope("Editor overlays", true);
						renderSystem->RenderPostLightingOverlays(m_EditorCamera);
					}
				}
				else if (vulkan) {
					// Sprites / particles (HDR) and icons / gizmos (overlay) for the Vulkan renderer
					if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
						ProfileScope scope("Sprites, icons, gizmos");
						renderSystem->RenderPostLighting(m_EditorCamera);
						renderSystem->RenderPostLightingOverlays(m_EditorCamera);
					}
				}
				break;
			}
			case SceneState::Simulate:
			{
				m_EditorCamera.SetAllowFlyCamera(m_ViewportPanel.IsViewportHovered() && !m_ViewportPanel.IsTransforming());
				m_EditorCamera.OnUpdate(ts);
				
				{
					ProfileScope scope("Scene (systems + geometry)");
					m_ActiveScene->OnUpdateSimulation(ts, m_EditorCamera);
				}

				if (DeferredRenderer::IsEnabled() && !vulkan) {
					{ ProfileScope scope("Lighting", true); DeferredRenderer::ExecuteLightingPass(m_Framebuffer); }
					
					// Render skybox, grid, sprites AFTER lighting (affected by bloom)
					if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
						renderSystem->RenderPostLighting(m_EditorCamera);
					}

					// Post-processing (bloom + tone mapping) on complete scene
					DeferredRenderer::ExecutePostProcessing(m_Framebuffer);

					// Render billboards, gizmos, frustums AFTER post-processing (not affected by bloom)
					if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
						renderSystem->RenderPostLightingOverlays(m_EditorCamera);
					}
				}
				else if (vulkan) {
					if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
						renderSystem->RenderPostLighting(m_EditorCamera);
						renderSystem->RenderPostLightingOverlays(m_EditorCamera);
					}
				}
				break;
			}
			case SceneState::Play:
			{
				{
					ProfileScope scope("Scene (systems + geometry)");
					m_ActiveScene->OnUpdateRuntime(ts);
				}

				if (DeferredRenderer::IsEnabled() && !vulkan) {
					{ ProfileScope scope("Lighting", true); DeferredRenderer::ExecuteLightingPass(m_Framebuffer); }
					
					// Render skybox, sprites AFTER lighting (runtime, affected by bloom)
					Entity camera = m_ActiveScene->GetPrimaryCameraEntity();
					if (camera) {
						auto& cameraComp = camera.GetComponent<CameraComponent>();
						auto& transformComp = camera.GetComponent<TransformComponent>();
						if (auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>()) {
							renderSystem->RenderPostLightingRuntime(cameraComp.Camera, m_ActiveScene->GetWorldTransform(camera));
						}
					}

					// Post-processing (bloom + tone mapping) on complete scene
					DeferredRenderer::ExecutePostProcessing(m_Framebuffer);
				}
				else if (vulkan) {
					Entity camera = m_ActiveScene->GetPrimaryCameraEntity();
					auto* renderSystem = m_ActiveScene->GetSystem<SceneRenderSystem>();
					if (camera && renderSystem)
						renderSystem->RenderPostLightingRuntime(camera.GetComponent<CameraComponent>().Camera, m_ActiveScene->GetWorldTransform(camera));
				}

				// Scene switches requested by scripts are applied after the frame finished
				ProcessScriptSceneRequests();
				ProcessGameRequests();
				break;
			}
		}

		// ✅ ENTITY PICKING
		auto [mx, my] = ImGui::GetMousePos();
		mx -= m_ViewportBounds[0].x;
		my -= m_ViewportBounds[0].y;
		glm::vec2 viewportSize = m_ViewportBounds[1] - m_ViewportBounds[0];
		my = viewportSize.y - my;
		int mouseX = (int)mx;
		int mouseY = (int)my;

		// Box selection dragged last frame: the renderer reads the entity IDs inside it
		std::optional<glm::ivec4> boxRequest = m_ViewportPanel.GetBoxSelection().TakeRequest();

		// Vulkan: native scene renderer (editor camera, or the primary camera while playing)
		if (vulkan && m_ViewportSize.x > 0.0f && m_ViewportSize.y > 0.0f) {
			VulkanRenderView view;
			view.Width = (uint32_t)m_ViewportSize.x;
			view.Height = (uint32_t)m_ViewportSize.y;
			// Playing without a camera: the editor camera
			Entity camera = m_SceneState == SceneState::Play ? m_ActiveScene->GetPrimaryCameraEntity() : Entity();
			if (m_SceneState == SceneState::Play) {
				if (camera) {
					const glm::mat4 world = m_ActiveScene->GetWorldTransform(camera);
					view.Projection = camera.GetComponent<CameraComponent>().Camera.GetProjection();
					view.View = glm::inverse(world);
					view.CameraPosition = glm::vec3(world[3]);
					const auto& lens = camera.GetComponent<CameraComponent>();
					view.LensRadius = lens.GetLensRadius();
					view.LensFocus = lens.FocusDistance;
					view.LensBlades = lens.ApertureBlades;
				}
				else {
					view.View = m_EditorCamera.GetViewMatrix();
					view.Projection = m_EditorCamera.GetProjection();
					view.CameraPosition = m_EditorCamera.GetPosition();
				}
				view.DrawGrid = false;
			}
			else {
				view.View = m_EditorCamera.GetViewMatrix();
				view.Projection = m_EditorCamera.GetProjection();
				view.CameraPosition = m_EditorCamera.GetPosition();
				if (m_EditorCamera.IsOrthographic()) view.FocusDistance = glm::length(m_EditorCamera.GetFocalPoint() - m_EditorCamera.GetPosition());
				switch (m_ViewportPanel.GetSettings().Shading) {
					case ViewportShading::Rendered:          view.Wireframe = 0; break;
					case ViewportShading::RenderedWireframe: view.Wireframe = 1; break;
					case ViewportShading::Wireframe:         view.Wireframe = 2; break;
				}
				if (boxRequest) { view.PickRect = *boxRequest; boxRequest.reset(); }
				// Selected entities and their children (a selected parent outlines its whole hierarchy)
				std::vector<Entity> pending(m_Selection.GetAll().begin(), m_Selection.GetAll().end());
				while (!pending.empty() && view.Selected.size() < 4096) {
					Entity e = pending.back();
					pending.pop_back();
					if (!e) continue;
					view.Selected.push_back(static_cast<int>(static_cast<uint32_t>(e)));
					for (Entity child : m_ActiveScene->GetChildren(e)) pending.push_back(child);
				}
			}
			if (mouseX >= 0 && mouseY >= 0 && mouseX < (int)viewportSize.x && mouseY < (int)viewportSize.y) {
				view.PickX = mouseX;
				view.PickY = mouseY;
			}
			// Debug / collider overlays go through Renderer2D: record them before the scene is drawn
			{ ProfileScope scope("Selection / debug overlay", true); OnOverlayRender(); }
			m_Benchmark.Animate(*m_ActiveScene);
			m_Benchmark.Override(view);
			if (m_Soak.IsActive()) m_Soak.Override(view.Width, view.Height);
			{
				ProfileScope scope("Vulkan scene", true);
				VulkanSceneRenderer::Get().Render(*m_ActiveScene, view);
			}
			m_Benchmark.EndFrame();
		}

		if (vulkan) {
			const int picked = VulkanSceneRenderer::Get().GetPickedEntity();
			m_HoveredEntity = picked < 0 ? Entity() : Entity((entt::entity)picked, m_ActiveScene.get());
		}
		else if (mouseX >= 0 && mouseY >= 0 && mouseX < (int)viewportSize.x && mouseY < (int)viewportSize.y) {
			int pixelData;
			if (DeferredRenderer::IsEnabled()) {
				// Read from G-Buffer entity ID attachment first (for 3D meshes)
				pixelData = DeferredRenderer::ReadEntityID(mouseX, mouseY);
				
				// If G-Buffer has no entity at this pixel, check the scene FB
				// (billboards/sprites write entity IDs to scene FB, not G-Buffer)
				if (pixelData == -1) {
					pixelData = m_Framebuffer->ReadPixel(1, mouseX, mouseY);
				}
			} else {
				pixelData = m_Framebuffer->ReadPixel(1, mouseX, mouseY);
			}
			m_HoveredEntity = pixelData == -1 ? Entity() : Entity((entt::entity)pixelData, m_ActiveScene.get());
		}

		ResolveBoxSelection(boxRequest);
		m_ViewportPanel.SetHoveredEntity(m_HoveredEntity);
		m_StatsPanel.SetHoveredEntity(m_HoveredEntity);
		m_StatsPanel.SetContext(m_ActiveScene);

		if (!vulkan) { ProfileScope scope("Selection / debug overlay", true); OnOverlayRender(); }

		m_Framebuffer->Unbind();

		// Main view statistics, before the previews below reset/pollute the renderer stats
		{
			FrameProfiler::RenderCounters counters;
			const auto deferred = DeferredRenderer::GetStats();
			const auto stats2D = Renderer2D::GetStats();
			const auto stats3D = Renderer3D::GetStats();
			counters.GeometryDrawCalls = deferred.GeometryDrawCalls + stats3D.DrawCalls;
			counters.LightingDrawCalls = deferred.LightingDrawCalls;
			counters.Meshes = deferred.MeshCount + stats3D.MeshCount;
			counters.CulledMeshes = deferred.CulledMeshes;
			counters.Triangles = static_cast<uint64_t>(deferred.TriangleCount) + stats3D.TriangleCount;
			counters.DrawCalls2D = stats2D.DrawCalls;
			counters.Quads2D = stats2D.QuadCount;
			if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
				const auto& vk = VulkanSceneRenderer::Get().GetStats();
				counters.GeometryDrawCalls = vk.DrawCalls + vk.ShadowDrawCalls;
				counters.LightingDrawCalls = 0;
				counters.Meshes = vk.Meshes;
				counters.CulledMeshes = vk.Culled;
				counters.Triangles = vk.Triangles;
				FrameProfiler::ReportGpuTime("Vulkan scene", vk.GpuMs);
			}
			FrameProfiler::SetRenderCounters(counters);
		}
		FrameProfiler::Begin("Previews (materials, camera)", true);

		// ========================================
		// CAMERA PREVIEW RENDERING (after main scene, separate pass)
		// ========================================

		// Material Editor Preview (has own UBOs but shares bindings)
		m_MaterialGraphPanel.OnUpdate(ts.GetSeconds());
		
		Entity selectedEntity = m_Selection.GetActive();
		if (selectedEntity && selectedEntity.HasComponent<CameraComponent>() && m_SceneState == SceneState::Edit) {
			m_CameraPreview.Render(*m_ActiveScene, selectedEntity, m_EditorCamera);
		}

		FrameProfiler::End();

		if (m_ThumbnailCapture.Tick()) CaptureProjectThumbnail();
	}

	void EditorLayer::OnImGuiRender() {
		LNX_PROFILE_FUNCTION();
		ProfileScope uiScope("Editor UI (ImGui build)");

		// Lunexi theme: user's saved preset (overrides the engine's base style once)
		static bool s_ThemeLoaded = false;
		if (!s_ThemeLoaded) { UI::Theme::LoadUserPreference(); s_ThemeLoaded = true; }

		static bool dockspaceOpen = true;
		static bool opt_fullscreen_persistant = true;
		bool opt_fullscreen = opt_fullscreen_persistant;
		static ImGuiDockNodeFlags dockspace_flags = ImGuiDockNodeFlags_None;

		ImGuiWindowFlags window_flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking;
		if (opt_fullscreen) {
			ImGuiViewport* viewport = ImGui::GetMainViewport();
			ImGui::SetNextWindowPos(viewport->Pos);
			ImGui::SetNextWindowSize(viewport->Size);
			ImGui::SetNextWindowViewport(viewport->ID);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
			window_flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
			window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
		}

		if (dockspace_flags & ImGuiDockNodeFlags_PassthruCentralNode)
			window_flags |= ImGuiWindowFlags_NoBackground;

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f,0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 22.0f)); // Increase menu bar height for the owning window
		ImGui::Begin("DockSpace Demo", &dockspaceOpen, window_flags);
		ImGui::PopStyleVar(); // FramePadding for menu bar height
		ImGui::PopStyleVar();

		if (opt_fullscreen)
			ImGui::PopStyleVar(2);

		// DockSpace
		ImGuiIO& io = ImGui::GetIO();
		ImGuiStyle& style = ImGui::GetStyle();
		float minWinSizeX = style.WindowMinSize.x;
		style.WindowMinSize.x = 370.0f;
		if (io.ConfigFlags & ImGuiConfigFlags_DockingEnable) {
			ImGuiID dockspace_id = ImGui::GetID("MyDockSpace");
			ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f), dockspace_flags);
		}

		style.WindowMinSize.x = minWinSizeX;

		// Render MenuBar using MenuBarPanel
		{ ProfileScope scope("MenuBar"); m_MenuBarPanel.OnImGuiRender(); }

		// Render all panels
		{ ProfileScope scope("SceneHierarchy"); m_SceneHierarchyPanel.OnImGuiRender(); }
		{ ProfileScope scope("Properties"); m_PropertiesPanel.OnImGuiRender(); }
		{ ProfileScope scope("ContentBrowser"); m_ContentBrowserPanel.OnImGuiRender(); }
		{ ProfileScope scope("MaterialGraph"); m_MaterialGraphPanel.OnImGuiRender(); }
		m_BlueprintEditorPanel.SetContext(m_ActiveScene);
		m_BlueprintEditorPanel.OnImGuiRender();
		m_AudioMixerPanel.OnImGuiRender();
		m_AudioEditorPanel.OnImGuiRender();
		{
			// Animation editor follows the selection (only rigged entities retarget it)
			m_AnimationEditorPanel.SetContext(m_SceneState == SceneState::Edit ? m_ActiveScene : nullptr);
			Entity sel = m_Selection.GetActive();
			if (sel && sel.HasComponent<AnimatorComponent>()) m_AnimationEditorPanel.SetSelectedEntity(sel);
			m_AnimationEditorPanel.OnImGuiRender();

			// Permanent playback timeline (docked above the Content Browser)
			m_TimelinePanel.SetContext(m_ActiveScene, m_SceneState != SceneState::Edit);
			m_TimelinePanel.SetSelectedEntity(sel);
			m_TimelinePanel.OnImGuiRender();
		}
		{ ProfileScope scope("Stats"); m_StatsPanel.OnImGuiRender(); }
		{ ProfileScope scope("Settings"); m_SettingsPanel.OnImGuiRender(); }
		{ ProfileScope scope("Console"); m_ConsolePanel.OnImGuiRender(); }
		m_InputSettingsPanel.OnImGuiRender();
		{ ProfileScope scope("JobSystem"); m_JobSystemPanel.OnImGuiRender(); }
		m_MeshImportModal.OnImGuiRender();  // NEW: Mesh import modal
		m_OutlinePreferencesPanel.OnImGuiRender();


		Entity selectedEntity = m_Selection.GetActive();
		
		// Sincronizar la entidad seleccionada con PropertiesPanel
		m_PropertiesPanel.SetSelectedEntity(selectedEntity);
		
		// Pass camera preview framebuffer only if a camera is selected
		Ref<Framebuffer> cameraPreview = nullptr;
		if (selectedEntity && selectedEntity.HasComponent<CameraComponent>() && m_SceneState == SceneState::Edit) {
			cameraPreview = m_CameraPreview.GetFramebuffer();
		}
		
		ProfileScope viewportScope("Viewport panel");
		m_ViewportPanel.OnImGuiRender(m_Framebuffer, cameraPreview, m_EditorCamera, m_GizmoOperation, m_ToolbarPanel,
			m_SceneState, (bool)m_ActiveScene, m_GizmoSettingsPanel);
		
		// ========================================
		// RENDER GIZMO SETTINGS PANEL (overlay on viewport)
		// ========================================
		bool toolbarEnabled = m_SceneState == SceneState::Edit && m_ActiveScene;
		m_GizmoSettingsPanel.OnImGuiRender(
			glm::vec2(m_ViewportBounds[0].x, m_ViewportBounds[0].y),
			glm::vec2(m_ViewportSize.x, m_ViewportSize.y),
			toolbarEnabled
		);

		UpdateUndoHistory();
		ImGui::End();

		// Startup project browser: rendered last so it covers the editor (incl. floating toolbars)
		m_ProjectLauncher.OnImGuiRender();
	}

	void EditorLayer::OnEvent(Lunex::Event& e) {
		// The mouse wheel only zooms the viewport cameras while the mouse is over the viewport
		// (scrolling the node editor, inspector or content browser must not zoom the scene)
		const bool scrollElsewhere = e.GetEventType() == EventType::MouseScrolled && !m_ViewportPanel.IsViewportHovered();
		if (!scrollElsewhere) {
			m_CameraController.OnEvent(e);
			if (m_SceneState == SceneState::Edit) {
				m_EditorCamera.OnEvent(e);
			}
		}
		
		// Forward events to Content Browser for file drop
		m_ContentBrowserPanel.OnEvent(e);

		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<KeyPressedEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnKeyPressed));
		dispatcher.Dispatch<KeyReleasedEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnKeyReleased));
		dispatcher.Dispatch<MouseButtonPressedEvent>(LNX_BIND_EVENT_FN(EditorLayer::OnMouseButtonPressed));
	}

	bool EditorLayer::OnKeyPressed(KeyPressedEvent& e) {
		if (e.GetRepeatCount() > 0)
			return false;

		// Convert to KeyModifiers format
		uint8_t modifiers = KeyModifiers::None;
		if (Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl))
			modifiers |= KeyModifiers::Ctrl;
		if (Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift))
			modifiers |= KeyModifiers::Shift;
		if (Input::IsKeyPressed(Key::LeftAlt) || Input::IsKeyPressed(Key::RightAlt))
			modifiers |= KeyModifiers::Alt;

		// G / R / S running: the keyboard belongs to it (axis locks, typed amounts, Enter / Escape)
		if (m_ViewportPanel.IsModalTransformActive()) return false;

		// The game has the mouse: Escape gives it back to the editor, a click on the viewport takes it again
		if (e.GetKeyCode() == Key::Escape && m_SceneState == SceneState::Play && Input::IsCursorLocked()) {
			Input::SetCursorLocked(false);
			m_MouseReleased = true;
		}

		// F = frame the selection (Unreal/Unity style)
		if (e.GetKeyCode() == Key::F && modifiers == KeyModifiers::None && m_SceneState != SceneState::Play &&
			m_ViewportPanel.IsViewportFocused() && !ImGui::GetIO().WantTextInput) {
			FocusSelectedEntity();
		}

		// Numpad views (Blender): 1/3/7 front/right/top (Ctrl: opposite), 5 persp/ortho, 9 opposite,
		// 2/4/6/8 orbit, 0 view from the selected camera, . frame selection
		if (m_SceneState != SceneState::Play && (m_ViewportPanel.IsViewportHovered() || m_ViewportPanel.IsViewportFocused()) &&
			!ImGui::GetIO().WantTextInput) {
			using VA = EditorCamera::ViewAxis;
			const bool ctrl = Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl);
			const float step = glm::radians(15.0f);
			switch (e.GetKeyCode()) {
				case Key::KP1: m_EditorCamera.SnapToAxis(ctrl ? VA::Back : VA::Front); break;
				case Key::KP3: m_EditorCamera.SnapToAxis(ctrl ? VA::Left : VA::Right); break;
				case Key::KP7: m_EditorCamera.SnapToAxis(ctrl ? VA::Bottom : VA::Top); break;
				case Key::KP9: m_EditorCamera.ViewOpposite(); break;
				case Key::KP5: m_EditorCamera.ToggleOrthographic(); break;
				case Key::KP4: m_EditorCamera.Orbit(-step, 0.0f); break;
				case Key::KP6: m_EditorCamera.Orbit(step, 0.0f); break;
				case Key::KP8: m_EditorCamera.Orbit(0.0f, -step); break;
				case Key::KP2: m_EditorCamera.Orbit(0.0f, step); break;
				case Key::KPDecimal: FocusSelectedEntity(); break;
				case Key::KP0: {
					Entity cam = m_Selection.GetActive();
					if (!cam || !cam.HasComponent<CameraComponent>()) {
						// Like Blender: the scene's primary camera
						cam = m_ActiveScene->GetPrimaryCameraEntity();
					}
					if (cam && cam.HasComponent<CameraComponent>()) {
						const glm::mat4 world = m_ActiveScene->GetWorldTransform(cam);
						m_EditorCamera.SetFromTransform(glm::vec3(world[3]), -glm::normalize(glm::vec3(world[2])));
					}
					break;
				}
				default: break;
			}
		}

		// Process through InputManager
		InputManager::Get().OnKeyPressed(static_cast<KeyCode>(e.GetKeyCode()), modifiers);

		return false;
	}

	// ============================================================================
	// VIEWPORT TOOLS
	// ============================================================================

	bool EditorLayer::CanUseViewportShortcut() const {
		return m_SceneState == SceneState::Edit && m_ActiveScene && m_ViewportPanel.IsViewportHovered() &&
			!ImGui::GetIO().WantTextInput && !m_EditorCamera.IsFlyCameraActive() && !m_ViewportPanel.IsTransforming();
	}

	void EditorLayer::RegisterViewportActions() {
		auto& registry = ActionRegistry::Get();
		auto add = [&](const char* name, const char* description, std::function<void()> run) {
			registry.Register(name, CreateRef<FunctionAction>(name, ActionContext::Pressed,
				[this, run](const ActionState&) { if (CanUseViewportShortcut()) run(); }, description, true));
		};
		using Mode = ModalTransform::Mode;
		add("Viewport.Move", "Move the selection with the mouse (X / Y / Z lock an axis, type an amount)",
			[this] { m_ViewportPanel.BeginModalTransform(Mode::Move); });
		add("Viewport.Rotate", "Rotate the selection with the mouse",
			[this] { m_ViewportPanel.BeginModalTransform(Mode::Rotate); });
		add("Viewport.Scale", "Scale the selection with the mouse",
			[this] { m_ViewportPanel.BeginModalTransform(Mode::Scale); });
		add("Viewport.Duplicate", "Duplicate the selection and move the copies",
			[this] { if (!m_EntityOperations.DuplicateSelection().empty()) m_ViewportPanel.BeginModalTransform(Mode::Move); });
		add("Viewport.Instance", "Instance the selection (shared materials) and move the copies",
			[this] { if (!m_EntityOperations.InstanceSelection().empty()) m_ViewportPanel.BeginModalTransform(Mode::Move); });
		add("Viewport.Delete", "Delete the selection",
			[this] { m_EntityOperations.DeleteSelection(); });
		add("Viewport.AddMenu", "Add an entity where the mouse points",
			[this] { m_ViewportPanel.OpenAddMenu(); });

		// Configs saved before these actions existed get their keys
		auto& input = InputManager::Get();
		input.BindDefault(Key::G, KeyModifiers::None, "Viewport.Move");
		input.BindDefault(Key::R, KeyModifiers::None, "Viewport.Rotate");
		input.BindDefault(Key::S, KeyModifiers::None, "Viewport.Scale");
		input.BindDefault(Key::D, KeyModifiers::Shift, "Viewport.Duplicate");
		input.BindDefault(Key::D, KeyModifiers::Alt, "Viewport.Instance");
		input.BindDefault(Key::X, KeyModifiers::None, "Viewport.Delete");
		input.BindDefault(Key::A, KeyModifiers::Shift, "Viewport.AddMenu");
	}

	void EditorLayer::SetSceneContext(const Ref<Scene>& scene) {
		m_Selection.Clear();
		m_EntityOperations.SetContext(scene);
		m_SceneHierarchyPanel.SetContext(scene);
		m_PropertiesPanel.SetContext(scene);
		m_ViewportPanel.SetScene(scene);
	}

	void EditorLayer::ResolveBoxSelection(const std::optional<glm::ivec4>& glRequest) {
		BoxSelection& box = m_ViewportPanel.GetBoxSelection();
		std::vector<int> ids;
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			// The Vulkan renderer copies the rectangle with the frame: it arrives a frame or two later
			if (VulkanSceneRenderer::Get().TakePickedRegion(ids)) box.Resolve(m_Selection, *m_ActiveScene, ids);
			return;
		}
		if (!glRequest) return;
		const glm::ivec4 r = *glRequest;
		// Meshes write their IDs into the G-Buffer, sprites and icons into the scene framebuffer
		if (DeferredRenderer::IsEnabled()) ids = DeferredRenderer::ReadEntityIDs(r.x, r.y, r.z, r.w);
		const std::vector<int> scene = m_Framebuffer->ReadIntegers(1, r.x, r.y, r.z, r.w);
		ids.insert(ids.end(), scene.begin(), scene.end());
		std::sort(ids.begin(), ids.end());
		ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
		ids.erase(std::remove(ids.begin(), ids.end(), -1), ids.end());
		box.Resolve(m_Selection, *m_ActiveScene, ids);
	}

	void EditorLayer::FocusSelectedEntity() {
		Entity entity = m_Selection.GetActive();
		if (!entity || !m_ActiveScene) return;

		glm::mat4 world = m_ActiveScene->GetWorldTransform(entity);
		glm::vec3 center = glm::vec3(world[3]);
		float radius = 1.0f;

		if (entity.HasComponent<MeshComponent>() && entity.GetComponent<MeshComponent>().MeshModel) {
			glm::vec3 mn(std::numeric_limits<float>::max()), mx(std::numeric_limits<float>::lowest());
			for (const auto& mesh : entity.GetComponent<MeshComponent>().MeshModel->GetMeshes()) {
				glm::vec3 a, b;
				Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), a, b);
				mn = glm::min(mn, a);
				mx = glm::max(mx, b);
			}
			if (mn.x <= mx.x) {
				center = (mn + mx) * 0.5f;
				radius = glm::length(mx - mn) * 0.5f;
			}
		}
		m_EditorCamera.Focus(center, radius);
	}

	bool EditorLayer::OnKeyReleased(KeyReleasedEvent& e) {
		// Convert to KeyModifiers format
		uint8_t modifiers = KeyModifiers::None;
		if (Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl))
			modifiers |= KeyModifiers::Ctrl;
		if (Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift))
			modifiers |= KeyModifiers::Shift;
		if (Input::IsKeyPressed(Key::LeftAlt) || Input::IsKeyPressed(Key::RightAlt))
			modifiers |= KeyModifiers::Alt;

		// Process through InputManager
		InputManager::Get().OnKeyReleased(static_cast<KeyCode>(e.GetKeyCode()), modifiers);

		return false;
	}

	bool EditorLayer::OnMouseButtonPressed(MouseButtonPressedEvent& e) {
		// ✅ PREVENT SELECTION when fly camera is active (right click held)
		if (m_EditorCamera.IsFlyCameraActive()) {
			return false; // Don't process clicks while flying
		}

		if (m_SceneState == SceneState::Play && Input::IsCursorLocked()) return false;
		if (m_SceneState == SceneState::Play && m_MouseReleased && m_ViewportPanel.IsViewportHovered() && !UISystem::IsPointerOverUI()) {
			m_MouseReleased = false;
			Input::SetCursorLocked(true);
			return false;
		}

		// ✅ MULTI-SELECTION RAY PICKING (Blender-style)
		if (e.GetMouseButton() == Mouse::ButtonLeft) {
			// Not when a viewport tool, an overlay or the game interface takes the click
			if (m_ViewportPanel.IsViewportHovered() && !m_ViewportPanel.IsTransforming() && !m_ViewportPanel.IsOverUI() &&
				!(m_SceneState == SceneState::Play && UISystem::IsPointerOverUI())) {
				const bool shift = Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift);
				const bool ctrl = Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl);
				m_Selection.Click(m_HoveredEntity, shift, ctrl);
			}
		}
		return false;
	}

	void EditorLayer::OnOverlayRender() {
		OverlaySettings settings;
		settings.Colliders2D = m_SettingsPanel.GetShowPhysicsColliders();
		settings.Colliders3D = m_SettingsPanel.GetShowPhysics3DColliders();
		settings.Collider2DColor = m_OutlinePreferencesPanel.GetCollider2DColor();
		settings.Collider3DColor = m_OutlinePreferencesPanel.GetCollider3DColor();
		settings.OutlineColor = m_OutlinePreferencesPanel.GetOutlineColor();
		settings.ColliderLineWidth = m_OutlinePreferencesPanel.GetColliderLineWidth();
		settings.GizmoLineWidth = m_OutlinePreferencesPanel.GetGizmoLineWidth();
		m_OverlayRenderer.Render(*m_ActiveScene, m_SceneState, m_EditorCamera, m_Selection, *m_Framebuffer, settings);
	}

	void EditorLayer::OpenMaterialNodes(const Ref<MaterialAsset>& material) {
		if (!material) return;
		if (auto project = ProjectManager::GetActiveProject()) m_MaterialGraphPanel.SetProjectAssets(project->GetAssetDirectory());
		m_MaterialGraphPanel.Open(material);
	}

	void EditorLayer::NewScene() {
		m_EditorScene = CreateRef<Scene>();
		m_ActiveScene = m_EditorScene;
		m_ActiveScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
		SetSceneContext(m_ActiveScene);
		m_EditorScenePath = std::filesystem::path();
	}

	void EditorLayer::OpenScene() {
		std::string filepath = FileDialogs::OpenFile("Lunex Scene (*.lunex)\0*.lunex\0");
		if (!filepath.empty())
			OpenScene(filepath);
	}

	void EditorLayer::OpenScene(const std::filesystem::path& path) {
		if (m_SceneState != SceneState::Edit)
			OnSceneStop();

		if (path.extension().string() != ".lunex") {
			LNX_LOG_WARN("Could not load {0} - not a scene file", path.filename().string());
			return;
		}

		Ref<Scene> newScene = CreateRef<Scene>();
		SceneSerializer serializer(newScene);
		if (serializer.Deserialize(path.string())) {
			m_EditorScene = newScene;
			m_EditorScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
			SetSceneContext(m_EditorScene);
			m_ActiveScene = m_EditorScene;
			m_EditorScenePath = path;
		}
	}

	void EditorLayer::SaveScene() {
		if (!m_EditorScenePath.empty())
			SerializeScene(m_ActiveScene, m_EditorScenePath);
		else
			SaveSceneAs();
	}

	void EditorLayer::SaveSceneAs() {
		std::string filepath = FileDialogs::SaveFile("Lunex Scene (*.lunex)\0*.lunex\0");
		if (!filepath.empty()) {
			SerializeScene(m_ActiveScene, filepath);
			m_EditorScenePath = filepath;
		}
	}

	// ============================================================================
	// GRAPHICS API SWITCH
	// ============================================================================

	void EditorLayer::SwitchGraphicsAPI(bool vulkan) {
		if (m_SceneState != SceneState::Edit) OnSceneStop();
		RHI::SetPreferredAPI(vulkan ? RHI::GraphicsAPI::Vulkan : RHI::GraphicsAPI::OpenGL);

		std::vector<std::string> args;
		auto project = ProjectManager::GetActiveProject();
		if (project) args.push_back(project->GetProjectPath().string());
		args.push_back(vulkan ? "--vulkan" : "--opengl");

		// This session (unsaved scene too) in a temp folder for the relaunched editor
		if (project && m_EditorScene) {
			EditorSessionState state;
			state.CameraPosition = m_EditorCamera.GetPosition();
			state.CameraForward = m_EditorCamera.GetForwardDirection();
			state.CameraDistance = m_EditorCamera.GetDistance();
			state.Orthographic = m_EditorCamera.IsOrthographic();
			for (Entity e : m_Selection.GetAll())
				if (e) state.Selected.push_back(static_cast<uint64_t>(e.GetUUID()));
			state.Window = GetMainWindowPlacement();
			state.ScenePath = m_EditorScenePath;
			if (state.Write(EditorSessionState::StateFile())) {
				SerializeScene(m_EditorScene, EditorSessionState::SceneFile());
				args.push_back(EditorSessionState::RestoreFlag);
				args.push_back(EditorSessionState::StateFile().string());
			}
		}
		LNX_LOG_INFO("Switching graphics API to {0}", vulkan ? "Vulkan" : "OpenGL");
		if (RestartApplication(args)) Application::Get().Close();
		else LNX_LOG_ERROR("Could not relaunch the editor; the new graphics API applies on the next start");
	}

	void EditorLayer::RestoreAfterGraphicsAPISwitch() {
		const std::filesystem::path stateFile = EditorSessionState::FromCommandLine();
		if (stateFile.empty()) return;
		const auto state = EditorSessionState::Read(stateFile);
		if (!state) return;

		const std::filesystem::path scene = stateFile.parent_path() / EditorSessionState::SceneFile().filename();
		if (std::filesystem::exists(scene)) {
			OpenScene(scene);
			m_EditorScenePath = state->ScenePath;   // Save keeps writing to the user's scene
		}
		m_EditorCamera.SetDistance(state->CameraDistance);
		m_EditorCamera.SetFromTransform(state->CameraPosition, state->CameraForward);
		m_EditorCamera.SetOrthographic(state->Orthographic);
		for (uint64_t id : state->Selected)
			if (Entity e = m_ActiveScene->GetEntityByUUID(UUID(id))) m_Selection.Add(e);
		UI_UpdateWindowTitle();
		if (state->Window) SetMainWindowPlacement(*state->Window);

		EditorSessionState::Discard(stateFile);
		LNX_LOG_INFO("Session restored after the graphics API switch ({0})", RHI::GraphicsAPIName(RHI::GetCurrentAPI()));
	}

	void EditorLayer::SerializeScene(Ref<Scene> scene, const std::filesystem::path& path) {
		SceneSerializer serializer(scene);
		serializer.Serialize(path.string());
		m_ThumbnailCapture.RequestIn(2);   // refresh the launcher thumbnail
	}

	void EditorLayer::CaptureProjectThumbnail() {
		auto project = ProjectManager::GetActiveProject();
		if (!project || !m_ActiveScene || m_SceneState != SceneState::Edit) return;
		ProjectThumbnailCapture::Capture(project->GetProjectDirectory(), *m_ActiveScene, m_CameraPreview, *m_Framebuffer, m_EditorCamera);
	}

	void EditorLayer::OnScenePlay() {
		if (m_SceneState == SceneState::Simulate)
			OnSceneStop();

		// What a save slot of this game remembers as its scene
		{
			std::string current;
			if (!m_EditorScenePath.empty() && Project::GetActive()) {
				std::error_code ec;
				const auto relative = std::filesystem::relative(m_EditorScenePath, Project::GetActiveAssetDirectory(), ec);
				current = ec || relative.empty() ? m_EditorScenePath.string() : relative.generic_string();
			}
			SaveGame::SetCurrentScene(current);
			SaveGame::ClearValues();
			UISystem::ConsumeActions();
		}
		m_SceneState = SceneState::Play;
		const auto started = std::chrono::steady_clock::now();
		m_ActiveScene = Scene::Copy(m_EditorScene);
		const auto copied = std::chrono::steady_clock::now();
		m_ActiveScene->OnRuntimeStart();
		LNX_LOG_INFO("Play: scene copied in {0} ms, started in {1} ms", std::chrono::duration<float, std::milli>(copied - started).count(), std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - copied).count());
		SetSceneContext(m_ActiveScene);
	}

	void EditorLayer::OnSceneSimulate() {
		if (m_SceneState == SceneState::Play)
			OnSceneStop();

		m_SceneState = SceneState::Simulate;
		m_ActiveScene = Scene::Copy(m_EditorScene);
		m_ActiveScene->OnSimulationStart();
		SetSceneContext(m_ActiveScene);
	}

	void EditorLayer::ProcessScriptSceneRequests() {
		std::string requested;
		if (!ScriptingEngine::ConsumePendingSceneLoad(requested))
			return;

		if (m_SceneState != SceneState::Play) {
			LNX_LOG_WARN("LoadScene('{0}') ignored: only available in Play mode", requested);
			return;
		}

		const std::filesystem::path scenePath = ResolveScenePath(requested);
		if (!std::filesystem::exists(scenePath)) {
			LNX_LOG_ERROR("LoadScene: scene not found: {0}", scenePath.string());
			return;
		}

		Ref<Scene> nextScene = CreateRef<Scene>();
		SceneSerializer serializer(nextScene);
		if (!serializer.Deserialize(scenePath.string())) {
			LNX_LOG_ERROR("LoadScene: failed to load {0}", scenePath.string());
			return;
		}

		SaveGame::SetCurrentScene(requested);
		SwapRuntimeScene(nextScene);
		LNX_LOG_INFO("LoadScene: switched to {0}", scenePath.filename().string());
	}

	std::filesystem::path EditorLayer::ResolveScenePath(const std::string& path) const {
		std::filesystem::path scenePath = path;
		if (scenePath.is_relative())
			scenePath = (Project::GetActive() ? Project::GetActiveAssetDirectory() : std::filesystem::path("assets")) / scenePath;
		return scenePath;
	}

	// Swaps only the runtime scene; m_EditorScene stays untouched so Stop returns to the scene being edited
	void EditorLayer::SwapRuntimeScene(const Ref<Scene>& next, const std::string& loadedSlot) {
		m_ActiveScene->OnRuntimeStop();
		m_ActiveScene = next;
		m_ActiveScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
		if (!loadedSlot.empty()) SaveGame::Restore(*m_ActiveScene, loadedSlot);
		m_ActiveScene->OnRuntimeStart();
		if (!loadedSlot.empty()) SaveGame::RestoreVelocities(*m_ActiveScene, loadedSlot);
		SetSceneContext(m_ActiveScene);
	}

	void EditorLayer::ProcessGameRequests() {
		if (m_SceneState != SceneState::Play) return;
		using CA = UIElementComponent::ClickAction;
		for (const UISystem::Action& action : UISystem::ConsumeActions()) {
			switch (action.Type) {
				case CA::LoadScene: {
					const std::filesystem::path path = ResolveScenePath(action.Target);
					Ref<Scene> next = CreateRef<Scene>();
					if (!std::filesystem::exists(path) || !SceneSerializer(next).Deserialize(path.string())) { LNX_LOG_ERROR("UI: scene not found: {0}", path.string()); break; }
					SaveGame::SetCurrentScene(action.Target);
					SwapRuntimeScene(next);
					return;   // the other actions belonged to the previous scene
				}
				case CA::Pause: Scene::SetTimeScale(0.0f); break;
				case CA::Resume: Scene::SetTimeScale(1.0f); break;
				case CA::QuitGame: Scene::RequestQuit(); break;
				case CA::SaveGame: SaveGame::Save(*m_ActiveScene, action.Target.empty() ? "slot1" : action.Target); break;
				case CA::LoadGame: SaveGame::RequestLoad(action.Target.empty() ? "slot1" : action.Target); break;
				default: break;
			}
		}

		std::string slot, scene;
		if (SaveGame::ConsumePendingLoad(slot, scene)) {
			Ref<Scene> next;
			const std::filesystem::path path = ResolveScenePath(scene);
			if (!scene.empty() && std::filesystem::exists(path)) {
				next = CreateRef<Scene>();
				if (!SceneSerializer(next).Deserialize(path.string())) next.reset();
			}
			// Saved from a scene that was never written to disk: the one being edited
			if (!next) next = Scene::Copy(m_EditorScene);
			SaveGame::SetCurrentScene(scene);
			SwapRuntimeScene(next, slot);
		}
		if (Scene::ConsumeQuitRequest()) OnSceneStop();
	}

	// Ctrl+Z / Ctrl+Y and the state watcher (Edit mode only)
	void EditorLayer::UpdateUndoHistory() {
		UndoHistory& history = UndoHistory::Get();
		ImGuiIO& io = ImGui::GetIO();
		if (m_SceneState == SceneState::Edit && m_EditorScene) {
			bool mouseDown = false, activity = false;
			for (int b = 0; b < ImGuiMouseButton_COUNT; b++) { mouseDown |= ImGui::IsMouseDown(b); activity |= ImGui::IsMouseReleased(b); }
			for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END && !activity; k++) activity = ImGui::IsKeyReleased(static_cast<ImGuiKey>(k));
			if (activity || io.MouseWheel != 0.0f) history.MarkActivity();
			const bool idle = !mouseDown && !ImGui::IsAnyItemActive() && !m_ViewportPanel.IsTransforming() && !ImGui::GetDragDropPayload();
			history.Update(m_EditorScene, idle);

			if (!io.WantTextInput && io.KeyCtrl && idle) {
				if (ImGui::IsKeyPressed(ImGuiKey_Z, true)) { if (io.KeyShift) history.Redo(); else history.Undo(); }
				else if (ImGui::IsKeyPressed(ImGuiKey_Y, true)) history.Redo();
			}
		}
		history.DrawPanel(&m_ShowHistory);
	}

	void EditorLayer::OnSceneStop() {
		LNX_CORE_ASSERT(m_SceneState == SceneState::Play || m_SceneState == SceneState::Simulate);

		if (m_SceneState == SceneState::Play)
			m_ActiveScene->OnRuntimeStop();
		else if (m_SceneState == SceneState::Simulate)
			m_ActiveScene->OnSimulationStop();

		m_MouseReleased = false;
		m_SceneState = SceneState::Edit;
		m_ActiveScene = m_EditorScene;
		SetSceneContext(m_ActiveScene);
	}

	// ============================================================================
	// PROJECT MANAGEMENT
	// ===========================================================================

	void EditorLayer::NewProject() {
		// Project creation lives in the launcher (no modal)
		m_ProjectLauncher.OpenCreate();
	}

	void EditorLayer::CreateProjectWithDialog(const std::string& name, const std::filesystem::path& location) {
		// Create project directory
		std::filesystem::path projectPath = location / name;
		std::filesystem::path projectFile = projectPath / "project.lunex";

		// Create new project
		Ref<Project> project = ProjectManager::New();
		project->SetName(name);
		project->GetConfig().AssetDirectory = "Assets";
		project->GetConfig().Width = 1920;
		project->GetConfig().Height = 1080;
		project->GetConfig().VSync = true;
		project->GetConfig().StartScene = "Scenes/SampleScene.lunex";

		// Save project (this will create directories and default scene)
		if (!ProjectManager::SaveActive(projectFile)) {
			LNX_LOG_ERROR("Failed to create project");
			m_ConsolePanel.AddLog("Failed to create project: " + name, LogLevel::Error, "Project");
			return;
		}

		// Update Content Browser to show project assets
		m_ContentBrowserPanel.SetRootDirectory(project->GetAssetDirectory());
		
		// Update hierarchy panel prefabs directory
		m_EntityOperations.SetPrefabsDirectory(project->GetAssetDirectory() / "Prefabs");
		
		// Update Console Panel with project directory for terminal
		m_ConsolePanel.SetProjectDirectory(project->GetProjectDirectory());

		// Load the default scene
		auto startScenePath = project->GetAssetFileSystemPath(project->GetConfig().StartScene);
		if (std::filesystem::exists(startScenePath)) {
			OpenScene(startScenePath);
		}
		else {
			// If default scene doesn't exist, create new empty scene
			NewScene();
		}

		m_ProjectLauncher.AddRecentProject(projectFile);
		m_ProjectLauncher.Close();
		m_ThumbnailCapture.RequestIn(120);

		UI_UpdateWindowTitle();
		m_ConsolePanel.AddLog("Project created: " + name, LogLevel::Info, "Project");
		LNX_LOG_INFO("Project created successfully at: {0}", projectPath.string());
	}

	void EditorLayer::OpenProject() {
		std::string filepath = FileDialogs::OpenFile("Lunex Project (*.lunex)\0*.lunex\0");
		if (!filepath.empty())
			OpenProject(filepath);
	}

	void EditorLayer::OpenProject(const std::filesystem::path& path) {
		if (m_SceneState != SceneState::Edit)
			OnSceneStop();

		if (path.extension().string() != ".lunex") {
			LNX_LOG_WARN("Could not load {0} - not a project file", path.filename().string());
			m_ConsolePanel.AddLog("Failed to open project: Not a .lunex file", LogLevel::Error, "Project");
			return;
		}

		Ref<Project> project = ProjectManager::Load(path);
		if (!project) {
			m_ConsolePanel.AddLog("Failed to load project: " + path.string(), LogLevel::Error, "Project");
			return;
		}

		m_ProjectLauncher.AddRecentProject(path);
		m_ProjectLauncher.Close();
		RenderPipelineRegistry::SetRequested(RenderEngineFromString(project->GetConfig().RenderEngine));
		m_ThumbnailCapture.RequestIn(120);   // once the start scene has rendered

		// Update Content Browser to show project assets
		m_ContentBrowserPanel.SetRootDirectory(project->GetAssetDirectory());
		
		// Update hierarchy panel prefabs directory
		m_EntityOperations.SetPrefabsDirectory(project->GetAssetDirectory() / "Prefabs");
		
		// Update Console Panel with project directory for terminal
		m_ConsolePanel.SetProjectDirectory(project->GetProjectDirectory());

		// ✅ Load outline preferences from project
		m_OutlinePreferencesPanel.LoadFromConfig(project->GetConfig().OutlinePreferences);

		// ✅ Load post-processing preferences from project
		m_SettingsPanel.LoadPostProcessFromConfig(project->GetConfig().PostProcessPreferences);

		// Load start scene if specified
		auto& config = project->GetConfig();
		if (!config.StartScene.empty()) {
			auto startScenePath = project->GetAssetFileSystemPath(config.StartScene);
			if (std::filesystem::exists(startScenePath)) {
				OpenScene(startScenePath);
			}
			else {
				LNX_LOG_WARN("Start scene not found: {0}", startScenePath.string());
				NewScene();
			}
		}
		else {
			NewScene();
		}

		UI_UpdateWindowTitle();
		m_ConsolePanel.AddLog("Project opened: " + project->GetName(), LogLevel::Info, "Project");

		// Relaunched by a graphics API switch: bring back the scene, camera, selection and window
		if (!m_APISwitchRestoreChecked) {
			m_APISwitchRestoreChecked = true;
			RestoreAfterGraphicsAPISwitch();
		}
	}

	void EditorLayer::SaveProject() {
		auto project = ProjectManager::GetActiveProject();
		if (!project) {
			LNX_LOG_ERROR("No active project!");
			m_ConsolePanel.AddLog("No active project to save", LogLevel::Error, "Project");
			return;
		}

		auto projectPath = project->GetProjectPath();
		if (projectPath.empty()) {
			SaveProjectAs();
			return;
		}

		// Save current scene first
		if (!m_EditorScenePath.empty()) {
			SerializeScene(m_ActiveScene, m_EditorScenePath);
		}

		if (ProjectManager::SaveActive(projectPath)) {
			m_ConsolePanel.AddLog("Project saved: " + project->GetName(), LogLevel::Info, "Project");
		}
		else {
			m_ConsolePanel.AddLog("Failed to save project", LogLevel::Error, "Project");
		}
	}

	void EditorLayer::SaveProjectAs() {
		auto project = ProjectManager::GetActiveProject();
		if (!project) {
			LNX_LOG_ERROR("No active project!");
			return;
		}

		std::string filepath = FileDialogs::SaveFile("Lunex Project (*.lunex)\0*.lunex\0");
		if (!filepath.empty()) {
			// Ensure .lunex extension
			std::filesystem::path path(filepath);
			if (path.extension() != ".lunex") {
				path += ".lunex";
			}

			// Update project name from filename
			project->SetName(path.stem().string());

			// Set asset directory relative to project file
			project->GetConfig().AssetDirectory = "Assets";

			if (ProjectManager::SaveActive(path)) {
				m_ConsolePanel.AddLog("Project saved as: " + path.string(), LogLevel::Info, "Project");
				UI_UpdateWindowTitle();
			}
			else {
				m_ConsolePanel.AddLog("Failed to save project", LogLevel::Error, "Project");
			}
		}
	}

	void EditorLayer::UI_UpdateWindowTitle() {
		auto project = ProjectManager::GetActiveProject();
		std::string title = "Lunex Editor";

		if (project) {
			title += " - " + project->GetName();
			m_MenuBarPanel.SetProjectName(project->GetName());
		}
		else {
			m_MenuBarPanel.SetProjectName("No Project");
		}
	}

	void EditorLayer::OnModelDropped(const std::filesystem::path& modelPath) {
		if (!MeshImporter::IsSupported(modelPath)) {
			LNX_LOG_WARN("Unsupported model format: {0}", modelPath.extension().string());
			m_ConsolePanel.AddLog("Unsupported model format: " + modelPath.extension().string(), LogLevel::Warning, "Import");
			return;
		}
		
		// Get the assets directory for output
		auto project = ProjectManager::GetActiveProject();
		std::filesystem::path outputDir = project ? project->GetAssetDirectory() : g_AssetPath;
		
		// Open the import modal
		m_MeshImportModal.Open(modelPath, outputDir);
		
		LNX_LOG_INFO("Opening mesh import modal for: {0}", modelPath.filename().string());
	}

	void EditorLayer::OnMeshAssetDropped(const std::filesystem::path& meshAssetPath) {
		if (m_SceneState != SceneState::Edit) {
			LNX_LOG_WARN("Cannot create entities while playing");
			return;
		}
		
		// Load the MeshAsset
		Ref<MeshAsset> meshAsset = MeshAsset::LoadFromFile(meshAssetPath);
		if (!meshAsset) {
			LNX_LOG_ERROR("Failed to load MeshAsset: {0}", meshAssetPath.string());
			m_ConsolePanel.AddLog("Failed to load mesh: " + meshAssetPath.filename().string(), LogLevel::Error, "Asset");
			return;
		}
		
		// Create entity with the mesh
		OnMeshImported(meshAsset);
	}

	void EditorLayer::OnMeshImported(Ref<MeshAsset> meshAsset) {
		if (!meshAsset || m_SceneState != SceneState::Edit) {
			return;
		}
		
		// Create a new entity with the mesh
		std::string entityName = meshAsset->GetName();
		if (entityName.empty()) {
			entityName = "Mesh";
		}
		
		Entity newEntity = m_ActiveScene->CreateEntity(entityName);
		
		// Add MeshComponent and set the MeshAsset
		auto& meshComp = newEntity.AddComponent<MeshComponent>();
		meshComp.SetMeshAsset(meshAsset);
		
		// MaterialComponent is added automatically by MeshComponent
		// but we ensure it exists
		if (!newEntity.HasComponent<MaterialComponent>()) {
			newEntity.AddComponent<MaterialComponent>();
		}
		
		// Select the new entity
		m_Selection.Select(newEntity);
		
		LNX_LOG_INFO("Created entity '{0}' with MeshAsset", entityName);
		m_ConsolePanel.AddLog("Created mesh entity: " + entityName, LogLevel::Info, "Scene");
	}
	
	void EditorLayer::OnPrefabDropped(const std::filesystem::path& prefabPath) {
		if (m_SceneState != SceneState::Edit) {
			LNX_LOG_WARN("Cannot instantiate prefabs while playing");
			return;
		}
		
		// Load the prefab
		Ref<Prefab> prefab = Prefab::LoadFromFile(prefabPath);
		if (!prefab) {
			LNX_LOG_ERROR("Failed to load prefab: {0}", prefabPath.string());
			m_ConsolePanel.AddLog("Failed to load prefab: " + prefabPath.filename().string(), LogLevel::Error, "Prefab");
			return;
		}
		
		// Instantiate the prefab at origin
		Entity rootEntity = prefab->Instantiate(m_ActiveScene, glm::vec3(0.0f));
		if (!rootEntity) {
			LNX_LOG_ERROR("Failed to instantiate prefab: {0}", prefabPath.string());
			m_ConsolePanel.AddLog("Failed to instantiate prefab: " + prefabPath.filename().string(), LogLevel::Error, "Prefab");
			return;
		}
		
		// Select the new entity
		m_Selection.Select(rootEntity);
		
		std::string prefabName = prefab->GetName();
		LNX_LOG_INFO("Instantiated prefab '{0}' with {1} entities", prefabName, prefab->GetEntityCount());
		m_ConsolePanel.AddLog("Instantiated prefab: " + prefabName, LogLevel::Info, "Scene");
	}

}