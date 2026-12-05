#pragma once

#include <Lunex.h>
#include "Renderer/Benchmark/RenderBenchmark.h"
#include "Renderer/Benchmark/SoakTest.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Editor/Viewport/CameraPreviewRenderer.h"
#include "Editor/Viewport/Overlays/SceneOverlayRenderer.h"
#include "Editor/Project/ProjectThumbnailCapture.h"
#include "Editor/Scripting/ScriptAutoCompiler.h"
#include "Editor/Scene/SceneSession.h"
#include "Editor/Project/ProjectController.h"
#include "../Panels/SceneHierarchyPanel.h"
#include "../Panels/Properties/PropertiesPanel.h"
#include "../Panels/ContentBrowser/ContentBrowserPanel.h"
#include "../Panels/MaterialGraphPanel.h"
#include "../Panels/TimelinePanel.h"
#include "../Panels/BlueprintEditorPanel.h"
#include "../Panels/AudioMixerPanel.h"
#include "../Panels/AudioEditorPanel.h"
#include "../Panels/AnimationEditorPanel.h"
#include "../Panels/StatsPanel.h"
#include "../Panels/SettingsPanel.h"
#include "../Panels/ViewportPanel.h"
#include "../Panels/ToolbarPanel.h"  // This includes SceneMode.h and defines SceneState alias
#include "../Panels/ConsolePanel.h"
#include "../Panels/MenuBarPanel.h"
#include "../Panels/ProjectLauncherPanel.h"
#include "../Panels/InputSettingsPanel.h"
#include "../Panels/GizmoSettingsPanel.h"
#include "../Panels/JobSystemPanel.h"
#include "../Panels/MeshImportModal.h"
#include "../Panels/OutlinePreferencesPanel.h"

#include "Scene/Camera/EditorCamera.h"
#include "Scene/Systems/SceneRenderSystem.h"
// Note: SceneMode.h is included via ToolbarPanel.h

namespace Lunex {
	// Note: SceneState alias is defined in ToolbarPanel.h
	
	class EditorLayer : public Layer {
		public:
			EditorLayer();
			virtual ~EditorLayer() = default;
			
			virtual void OnAttach() override;
			virtual void OnDetach() override;
			
			void OnUpdate(Timestep ts) override;
			virtual void OnImGuiRender() override;
			void OnEvent(Event& e) override;
			
		private:
			bool OnKeyPressed(KeyPressedEvent& e);
			bool OnKeyReleased(KeyReleasedEvent& e);
			bool OnMouseButtonPressed(MouseButtonPressedEvent& e);
			
			void OnOverlayRender();
			
			// ========================================
			// Input Actions Registration
			// ========================================
			void RegisterEditorActions();
			// Scene session and project controller -> panels, selection, console
			void ConnectSessions();
// The scene the panels, the selection and the entity operations work on (clears the selection)
			void SetSceneContext(const Ref<Scene>& scene);
			// Box selection: what the renderer found inside the dragged rectangle
			void ResolveBoxSelection(const std::optional<glm::ivec4>& glRequest);
			
			// A project was created or opened: panels, preferences, start scene
			void OnProjectLoaded(const Ref<Project>& project);

			void UpdateUndoHistory();
			bool m_ShowHistory = false;
			void OpenMaterialNodes(const Ref<MaterialAsset>& material);

			// Graphics API switch: relaunch on the other API keeping scene (unsaved too), camera, selection
			void SwitchGraphicsAPI(bool vulkan);
			void RestoreAfterGraphicsAPISwitch();
			bool m_APISwitchRestoreChecked = false;
			
void FocusSelectedEntity();

		ScriptAutoCompiler m_ScriptCompiler;   // compile-on-save of the scene's scripts

			// UI Refresh
			void UI_UpdateWindowTitle();
			
			// Launcher thumbnail: captured from the primary camera a few frames after
			// a project opens / a scene is saved
			void CaptureProjectThumbnail();
			ProjectThumbnailCapture m_ThumbnailCapture;

			// Mesh Import
			void OnModelDropped(const std::filesystem::path& modelPath);
			void OnMeshAssetDropped(const std::filesystem::path& meshAssetPath);
			void OnMeshImported(Ref<MeshAsset> meshAsset);
			
			// Prefab
			void OnPrefabDropped(const std::filesystem::path& prefabPath);
			
		private:
			OrthographicCameraController m_CameraController;
			
			// Temp
			Ref<VertexArray> m_SquareVA;
			Ref<Framebuffer> m_Framebuffer;
			CameraPreviewRenderer m_CameraPreview;
			SceneOverlayRenderer m_OverlayRenderer;
			
			SceneSession m_Scenes;
			ProjectController m_Projects{ m_Scenes };
Entity m_SquareEntity;
			Entity m_CameraEntity;
			Entity m_SecondCamera;
			Entity m_HoveredEntity;
			
			bool m_PrimaryCamera = true;
			
			EditorCamera m_EditorCamera;
			RenderBenchmark m_Benchmark;
			SoakTest m_Soak;
			
			Ref<Texture2D> m_CheckerboardTexture;
			
			glm::vec2 m_ViewportSize = { 0.0f, 0.0f };
			glm::vec2 m_ViewportBounds[2];
			
			glm::vec4 m_SquareColor = { 0.2f, 0.3f, 0.8f, 1.0f };
			
			GizmoOperation m_GizmoOperation = GizmoOperation::None;
			
bool m_MouseReleased = false;       // the game wants the mouse, Escape gave it back
			
			// Selection and what can be done with it (shared by the hierarchy, the viewport and the actions)
			EntitySelection m_Selection;
			EntityOperations m_EntityOperations{ m_Selection };

			// Panels
			SceneHierarchyPanel m_SceneHierarchyPanel;
			PropertiesPanel m_PropertiesPanel;
			ContentBrowserPanel m_ContentBrowserPanel;
			MaterialGraphPanel m_MaterialGraphPanel;
			TimelinePanel m_TimelinePanel;
			BlueprintEditorPanel m_BlueprintEditorPanel;
			AudioMixerPanel m_AudioMixerPanel;
			AudioEditorPanel m_AudioEditorPanel;
			AnimationEditorPanel m_AnimationEditorPanel;
StatsPanel m_StatsPanel;
			SettingsPanel m_SettingsPanel;
			ViewportPanel m_ViewportPanel;
			ToolbarPanel m_ToolbarPanel;
			ConsolePanel m_ConsolePanel;
			MenuBarPanel m_MenuBarPanel;
ProjectLauncherPanel m_ProjectLauncher;
InputSettingsPanel m_InputSettingsPanel;
			GizmoSettingsPanel m_GizmoSettingsPanel;
			JobSystemPanel m_JobSystemPanel;
			MeshImportModal m_MeshImportModal;
			OutlinePreferencesPanel m_OutlinePreferencesPanel;
			
			// Editor resources
			Ref<Texture2D> m_IconPlay, m_IconSimulate, m_IconStop;
			
		private:
			std::string m_InitialScenePath;
	};
}
