#pragma once

/**
 * @file EditorLayer.h
 * @brief The editor's application layer: it owns the editor's tools and panels and connects
 * them. The work itself is done by the collaborating classes (SceneSession, ProjectController,
 * EntityOperations, the viewport renderers, the panels...); the layer wires their callbacks
 * together in OnAttach and runs each frame in order.
 */

#include <Lunex.h>
#include "Events/FileDropEvent.h"
#include "Renderer/Benchmark/RenderBenchmark.h"
#include "Renderer/Benchmark/SoakTest.h"
#include "Editor/UiTest/UiDriver.h"
#include "Scene/Camera/EditorCamera.h"

#include "Editor/Loading/EditorLoading.h"
#include "Editor/Preferences/FramePacing.h"
#include "Editor/Viewport/ScenePicture.h"
#include "Editor/Scene/SceneDialog.h"
#include "Editor/Scene/SceneSession.h"
#include "Editor/Scene/UnsavedWork.h"
#include "Editor/Project/ProjectController.h"
#include "Editor/Project/ProjectAutosave.h"
#include "Editor/Project/SourceFileWatch.h"
#include "Editor/Project/ProjectThumbnailCapture.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Editor/Entities/AssetPlacement.h"
#include "Editor/Session/GraphicsAPISwitch.h"
#include "Editor/Scripting/ScriptAutoCompiler.h"
#include "Editor/Viewport/CameraPreviewRenderer.h"
#include "Editor/Viewport/CameraViewLock.h"
#include "Editor/Viewport/SceneViews.h"
#include "Editor/Viewport/Overlays/SceneOverlayRenderer.h"
#include "Editor/Layout/EditorDockspace.h"

#include "Editor/Commands/SearchEverything.h"
#include "Panels/SceneHierarchyPanel.h"
#include "Panels/Properties/PropertiesPanel.h"
#include "Panels/ContentBrowser/ContentBrowserPanel.h"
#include "Panels/MaterialGraphPanel.h"
#include "Panels/TimelinePanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/Geometry/GeometryNodesPanel.h"
#include "Panels/AnimGraphPanel.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/Hair/HairStudioPanel.h"
#include "Panels/Simulation/SimulationPanel.h"
#include "Panels/Nature/NaturePanel.h"
#include "Panels/DataTablePanel.h"
#include "Panels/World/CloudMapPanel.h"
#include "Panels/Sequencer/SequencerPanel.h"
#include "Panels/PluginManagerPanel.h"
#include "Panels/AudioMixerPanel.h"
#include "Panels/CompileProjectPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Panels/SoundGraphPanel.h"
#include "Panels/MusicEditorPanel.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/UIEditorPanel.h"
#include "Panels/StatsPanel.h"
#include "Panels/Settings/SettingsPanel.h"
#include "Panels/World/WorldNodesPanel.h"
#include "Panels/ViewportPanel.h"
#include "Panels/ToolbarPanel.h"
#include "Panels/ConsolePanel.h"
#include "Panels/MenuBarPanel.h"
#include "Panels/ProjectLauncherPanel.h"
#include "Panels/InputSettingsPanel.h"
#include "Panels/GizmoSettingsPanel.h"
#include "Panels/JobSystemPanel.h"
#include "Panels/MultiplayerPanel.h"
#include "Panels/SceneCostPanel.h"
#include "Panels/MeshImportModal.h"
#include "Panels/OutlinePreferencesPanel.h"
#include "Viewport/SculptToolbar.h"
#include "Viewport/WeightPaintToolbar.h"
#include "Viewport/HairCombToolbar.h"

#include <optional>

namespace Lunex {

	class EditorLayer : public Layer {
	public:
		EditorLayer();
		~EditorLayer() override = default;

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(Timestep ts) override;
		void OnImGuiRender() override;
		void OnEvent(Event& e) override;

	private:
		// ---- Setup (OnAttach) ----
		void InitEngineServices();      // job system, input
		void RegisterEditorActions();
		void ConnectSessions();         // scene session, project controller -> panels, console
		void ConnectToolbar();
		void ConnectViewport();         // asset drops, focus
		void ConnectMenuBar();
		void ConnectAssetEditors();     // material and animation editors
		void ConnectPreferences();      // autosave into the project, graphics API switch
		void ConnectLauncher();
		void ConnectAutomation();       // render benchmark and soak test (environment scripts)

		// ---- Frame (OnUpdate) ----
		void ResizeViewport();
		void RenderViewport(Timestep ts);
		void RenderVulkanScene(Scene& scene, const std::optional<glm::ivec2>& mouse, const std::optional<glm::ivec4>& boxRequest);
		void RenderOverlays();          // selection outlines, colliders, skeletons
		void UpdateCameraLock();
		void CarrySelection();
		void ShowOverlays(Scene& scene, bool show);
		void RenderPreviews(Timestep ts);
		// Box selection: what the renderer found inside the dragged rectangle
		void ResolveBoxSelection(const std::optional<glm::ivec4>& glRequest);
		void RenderPanels();

		// ---- Input ----
		bool OnKeyPressed(KeyPressedEvent& e);
		bool OnFileDrop(FileDropEvent& e);   // model files dropped on the viewport: imported and placed
		bool OnKeyReleased(KeyReleasedEvent& e);
		bool OnMouseButtonPressed(MouseButtonPressedEvent& e);
		bool OnWindowClose(WindowCloseEvent& e);

		// ---- Reactions ----
		// The scene the panels, the selection and the entity operations work on (clears the selection)
		void SetSceneContext(const Ref<Scene>& scene);
		// A project was created or opened: panels, preferences, start scene
		void OnProjectLoaded(const Ref<Project>& project);
		void OpenMaterialNodes(const Ref<MaterialAsset>& material);
		void FocusSelectedEntity();
		void CaptureProjectThumbnail();
		void ShowProjectName();
		void ShowSceneName();           // in the menu bar, with * when it has unsaved changes
		void SwitchGraphicsAPI(bool vulkan);
		void SaveAll();

		// ---- Scene, project, selection ----
		SceneSession m_Scenes;
		UnsavedWork m_Unsaved{ m_Scenes };
		SceneDialog m_SceneDialog;
		ProjectController m_Projects{ m_Scenes };
		EditorLoading m_Loading{ m_Scenes };
		ProjectAutosave m_ProjectAutosave;
		SourceFileWatch m_SourceFiles;
		EntitySelection m_Selection;
		EntityOperations m_EntityOperations{ m_Selection };

		// ---- Viewport ----
		Ref<Framebuffer> m_Framebuffer;
		glm::vec2 m_ViewportSize{ 0.0f };
		EditorCamera m_EditorCamera;
		SceneViews m_SceneViews;               // where each scene is looked at from
		GizmoOperation m_GizmoOperation = GizmoOperation::None;
		Entity m_HoveredEntity;
		bool m_MouseReleased = false;   // the game wants the mouse, Escape gave it back
		SceneOverlayRenderer m_OverlayRenderer;
		CameraPreviewRenderer m_CameraPreview;
		CameraViewLock m_CameraLock;

		// ---- Panels ----
		EditorDockspace m_Dockspace;
		MenuBarPanel m_MenuBarPanel;
		ToolbarPanel m_ToolbarPanel;
		ViewportPanel m_ViewportPanel;
		GizmoSettingsPanel m_GizmoSettingsPanel;
		SceneHierarchyPanel m_SceneHierarchyPanel;
		PropertiesPanel m_PropertiesPanel;
		ContentBrowserPanel m_ContentBrowserPanel;
		MaterialGraphPanel m_MaterialGraphPanel;
		BlueprintEditorPanel m_BlueprintEditorPanel;
		GeometryNodesPanel m_GeometryNodesPanel;
		AnimGraphPanel m_AnimGraphPanel;
		BehaviorTreePanel m_BehaviorTreePanel;
		NaturePanel m_NaturePanel;
		HairStudioPanel m_HairStudioPanel;
		SimulationPanel m_SimulationPanel;
		DataTablePanel m_DataTablePanel;
		CloudMapPanel m_CloudMapPanel;
		SequencerPanel m_SequencerPanel{ m_Selection };
		PluginManagerPanel m_PluginManagerPanel;
		SculptToolbar m_SculptToolbar;   // Sculpt mode: the brushes where the gizmo settings are
		WeightPaintToolbar m_WeightPaintToolbar;   // Weight Paint mode: its tools there
		HairCombToolbar m_HairCombToolbar;         // Hair Comb mode: its tools there
		AnimationEditorPanel m_AnimationEditorPanel;
		TimelinePanel m_TimelinePanel;
		AudioMixerPanel m_AudioMixerPanel;
		UIEditorPanel m_UIEditorPanel{ m_Selection, m_EntityOperations };
		CompileProjectPanel m_CompileProject;
		AudioEditorPanel m_AudioEditorPanel;
		SoundGraphPanel m_SoundGraphPanel;
		MusicEditorPanel m_MusicEditorPanel;
		StatsPanel m_StatsPanel;
		SceneCostPanel m_SceneCostPanel;
		SettingsPanel m_SettingsPanel;
		WorldNodesPanel m_WorldNodesPanel;
		ConsolePanel m_ConsolePanel;
		InputSettingsPanel m_InputSettingsPanel;
		JobSystemPanel m_JobSystemPanel;
		MultiplayerPanel m_MultiplayerPanel;
		MeshImportModal m_MeshImportModal;
		OutlinePreferencesPanel m_OutlinePreferencesPanel;
		ProjectLauncherPanel m_ProjectLauncher;
		bool m_ShowHistory = false;
		SearchEverything m_Search;

		// ---- Tools ----
		AssetPlacement m_AssetPlacement{ m_Scenes, m_EntityOperations, m_MeshImportModal };
		GraphicsAPISwitch m_APISwitch{ m_Scenes, m_EditorCamera, m_Selection };
		ScriptAutoCompiler m_ScriptCompiler;           // compile-on-save of the scene's scripts
		ProjectThumbnailCapture m_ThumbnailCapture;    // launcher thumbnail, from the primary camera
		ScenePicture m_Picture;
		FramePacing m_FramePacing;
		RenderBenchmark m_Benchmark;
		SoakTest m_Soak;
		UiDriver m_UiTest;
	};

}
