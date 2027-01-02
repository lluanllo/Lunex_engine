/**
 * @file ViewportPanel.h
 * @brief The editor viewport window: shows the rendered image and hosts the viewport tools
 *
 * The panel only lays the tools out and routes input between them; each tool lives in its own
 * class under Viewport/ (transform gizmo, G / R / S, box selection, context menu, navigation
 * gizmo, floating bar, game UI, camera preview, mode selector and sculpt brush).
 */

#pragma once

#include "Core/Core.h"
#include "Renderer/FrameBuffer.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "GizmoSettingsPanel.h"
#include "ToolbarPanel.h"

#include "../Viewport/ViewportProjection.h"
#include "../Viewport/ViewportSettings.h"
#include "../Viewport/TransformGizmo.h"
#include "../Viewport/ModalTransform.h"
#include "../Viewport/BoxSelection.h"
#include "../Viewport/NavigationGizmo.h"
#include "../Viewport/GameUIOverlay.h"
#include "../Viewport/ViewportOverlayBar.h"
#include "../Viewport/ViewportContextMenu.h"
#include "../Viewport/ViewportModeSelector.h"
#include "../Viewport/PoseTool.h"
#include "../Viewport/ViewMenu.h"
#include "../Viewport/PoseTimelineBar.h"
#include "../Viewport/ScatterTool.h"
#include "../Viewport/TerrainSculptTool.h"
#include "../Viewport/WeightPaintTool.h"
#include "../Viewport/HairCombTool.h"
#include "../Viewport/ArmatureEditTool.h"
#include "../Viewport/SculptTextureBar.h"
#include "../Viewport/AudioReachTool.h"
#include "../Viewport/DecalTool.h"
#include "../Viewport/CableTool.h"
#include "../Viewport/JointTool.h"
#include "../Viewport/CurveTool.h"
#include "../Viewport/PhysicsHandTool.h"

#include <glm/glm.hpp>
#include <functional>
#include <filesystem>

namespace Lunex {

	class EntitySelection;
	class EntityOperations;
	class SceneViews;

	class ViewportPanel {
	public:
		using PathCallback = std::function<void(const std::filesystem::path&)>;

		ViewportPanel(EntitySelection& selection, EntityOperations& operations);

		// Scene whose entities and interface are edited here
		void SetScene(const Ref<Scene>& scene) { m_Hand.Cancel(); m_Scene = scene; }

		void OnImGuiRender(
			const Ref<Framebuffer>& framebuffer,
			const Ref<Framebuffer>& cameraPreviewFramebuffer,
			EditorCamera& editorCamera,
			GizmoOperation gizmoOperation,
			ToolbarPanel& toolbarPanel,
			SceneState sceneState,
			bool toolbarEnabled,
			const GizmoSettingsPanel& gizmoSettings
		);

		// The saved views its menu shows
		void SetViews(SceneViews& views) { m_Views = &views; }

		// ---- State ----
		bool IsViewportFocused() const { return m_ViewportFocused; }
		// Not behind another tab: the buttons that float over it are drawn only then
		bool IsVisible() const { return m_Visible; }
		bool IsViewportHovered() const { return m_ViewportHovered; }
		glm::vec2 GetViewportSize() const { return m_ViewportSize; }
		const glm::vec2* GetViewportBounds() const { return m_ViewportBounds; }
		// Bottom of the mode selector and its settings rows (screen y): tool bars go below it
		float GetModeHeaderBottom() const { return m_ModeSelector.GetBottom(); }
		// A tool owns the mouse (G / R / S, gizmo drag, box drag)
		bool IsTransforming() const;
		// The mouse is over something drawn on top of the image (a click there is not a pick)
		bool IsOverUI() const;
		// The keyboard belongs to the G / R / S transform
		bool IsModalTransformActive() const { return m_Modal.IsActive(); }
		// The selection is being moved, by the gizmo or by G / R / S
		bool IsMovingSelection() const { return m_Modal.IsActive() || m_Gizmo.IsDragging(); }
		// The mouse holds something of the physics (Simulate): the wheel is its
		bool IsHoldingBody() const { return m_Hand.IsHolding(); }

		// ---- Tools ----
		// Blender G / R / S on the selection
		void BeginModalTransform(ModalTransform::Mode mode);
		// Opens the right-click menu at the mouse (Shift+A: the add menu)
		void OpenAddMenu();
		BoxSelection& GetBoxSelection() { return m_BoxSelection; }
		ViewportSettings& GetSettings() { return m_Settings; }
		const ViewportSettings& GetSettings() const { return m_Settings; }
		GameUIOverlay& GetGameUI() { return m_GameUI; }
		CurveTool& GetCurveTool() { return m_CurveTool; }
		DecalTool& GetDecalTool() { return m_DecalTool; }
		CableTool& GetCableTool() { return m_CableTool; }
		ScatterTool& GetScatter() { return m_Scatter; }
		// Entity under the mouse (read from the renderer's ID image)
		void SetHoveredEntity(Entity entity) { m_HoveredEntity = entity; }

		// ---- Callbacks ----
		void SetOnSceneDropCallback(PathCallback callback) { m_OnSceneDrop = std::move(callback); }
		void SetOnModelDropCallback(PathCallback callback) { m_OnModelDrop = std::move(callback); }
		void SetOnNatureDropCallback(PathCallback callback) { m_OnNatureDrop = std::move(callback); }
		void SetOnSimulationDropCallback(std::function<void(const std::filesystem::path&, const glm::vec3&)> callback) { m_OnSimulationDrop = std::move(callback); }
		void SetOnHairDropCallback(std::function<void(const std::filesystem::path&, Entity)> callback) { m_OnHairDrop = std::move(callback); }
		void SetOnMeshAssetDropCallback(PathCallback callback) { m_OnMeshAssetDrop = std::move(callback); }
		void SetOnPrefabDropCallback(PathCallback callback) { m_OnPrefabDrop = std::move(callback); }
		// "Frame Selected" from the context menu
		void SetOnFocusCallback(std::function<void()> callback) { m_OnFocus = std::move(callback); }
		// "Camera to View" from the floating bar
		void SetOnCameraToViewCallback(std::function<void()> callback) { m_OnCameraToView = std::move(callback); }
		// "Edit Nodes" / "New" of the brush texture: open a material in the shading nodes
		void SetOnEditMaterialCallback(PathCallback callback) { m_SculptTexture.OnEditMaterial = std::move(callback); }

	private:
		void UpdateBounds();
		void DrawImage(const Ref<Framebuffer>& framebuffer);
		void HandleDragDrop();
		void DrawTransformTools(GizmoOperation operation, SceneState state);
		void HandleContextMenu(bool modalThisFrame);
		void DragSun(const ViewportRect& rect);

	private:
		EntitySelection& m_Selection;
		EntityOperations& m_Operations;
		Ref<Scene> m_Scene;
		Entity m_HoveredEntity;

		// Tools
		ViewportSettings m_Settings;
		TransformGizmo m_Gizmo;
		ModalTransform m_Modal;
		BoxSelection m_BoxSelection;
		NavigationGizmo m_NavigationGizmo;
		ViewMenu m_ViewMenu;
		SceneViews* m_Views = nullptr;
		GameUIOverlay m_GameUI;
		ViewportOverlayBar m_OverlayBar;
		ViewportContextMenu m_ContextMenu;
		ViewportModeSelector m_ModeSelector;   // Object / Sculpt / Pose mode
		PoseTool m_PoseTool;                   // Pose mode: bones, selection, gizmo, G / R / S, keys
		PoseTimelineBar m_PoseBar;             // Pose mode: the timeline at the bottom
		SculptTextureBar m_SculptTexture;      // Sculpt mode: the brush texture, at the bottom
		TerrainSculptTool m_Sculpt;
		ScatterTool m_Scatter;                  // Scatter mode: objects painted on the surfaces
		WeightPaintTool m_WeightPaint;          // Weight Paint mode: the brush and the bones
		HairCombTool m_HairComb;                // Hair Comb mode: the brush and the guides
		ArmatureEditTool m_ArmatureEdit;        // Edit Armature mode: joints dragged
		AudioReachTool m_AudioReach;            // Object mode: how far the selected sound is heard
		DecalTool m_DecalTool;                  // Object mode: the pins of the decals
		CableTool m_CableTool;                  // Object mode: the ends and the length of the selected cable
		JointTool m_JointTool;                  // Object mode: anchor, axis and limits of the selected joint
		CurveTool m_CurveTool;                  // Object mode: the curve or the route of the selected entity
		PhysicsHandTool m_Hand;                 // Simulate: grab, push and blow up what the physics moves
		GizmoOperation m_LastGizmo = GizmoOperation::None;

		// This frame
		ViewportProjection m_Projection;
		PivotPoint m_Pivot = PivotPoint::MedianPoint;
		TransformOrientation m_Orientation = TransformOrientation::Global;
		bool m_PendingAddMenu = false;
		bool m_RightPressHere = false;     // the right button went down over the image

		bool m_ViewportFocused = false;
		bool m_Visible = false;
		bool m_ViewportHovered = false;
		glm::vec2 m_ViewportSize = { 0.0f, 0.0f };
		glm::vec2 m_ViewportBounds[2] = { glm::vec2(0.0f), glm::vec2(0.0f) };

		PathCallback m_OnSceneDrop, m_OnModelDrop, m_OnMeshAssetDrop, m_OnPrefabDrop, m_OnNatureDrop;
		std::function<void(const std::filesystem::path&, const glm::vec3&)> m_OnSimulationDrop;   // and where it stands
		std::function<void(const std::filesystem::path&, Entity)> m_OnHairDrop;   // and the entity it goes on
		std::function<void()> m_OnFocus, m_OnCameraToView;
	};

} // namespace Lunex
