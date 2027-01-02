/**
 * @file ViewportPanel.cpp
 * @brief The editor viewport window: image, drag & drop and the routing between viewport tools
 */

#include "stpch.h"
#include "ViewportPanel.h"

#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "UI/LunexUI.h"
#include "Core/Application.h"
#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Scene/Components.h"
#include "Scene/World/World.h"
#include "Graph/NodeGraph.h"
#include "Audio/AudioAsset.h"
#include "Assets/Mesh/MeshImporter.h"
#include "Log/Log.h"

#include "../Editor/Selection/EntitySelection.h"
#include "../Editor/Entities/EntityOperations.h"
#include "../Editor/Sculpt/SculptSession.h"
#include "../Editor/Pose/PoseSession.h"
#include "../Editor/WeightPaint/WeightPaintSession.h"
#include "../Editor/HairComb/HairCombSession.h"
#include "../Viewport/CameraPreviewOverlay.h"
#include "../Viewport/SurfacePick.h"
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"

#include <imgui.h>
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace Lunex {

	namespace {
		// A right click opens the context menu; a longer press (or a drag) flies the camera
		constexpr float kRightClickMaxSeconds = 0.35f;
	}

	ViewportPanel::ViewportPanel(EntitySelection& selection, EntityOperations& operations)
		: m_Selection(selection), m_Operations(operations), m_Scatter(operations, selection) {}

	// ============================================================================
	// FRAME
	// ============================================================================

	void ViewportPanel::OnImGuiRender(
		const Ref<Framebuffer>& framebuffer,
		const Ref<Framebuffer>& cameraPreviewFramebuffer,
		EditorCamera& editorCamera,
		GizmoOperation gizmoOperation,
		ToolbarPanel& toolbarPanel,
		SceneState sceneState,
		bool toolbarEnabled,
		const GizmoSettingsPanel& gizmoSettings)
	{
		using namespace UI;
		m_Pivot = gizmoSettings.GetPivotPoint();
		m_Orientation = gizmoSettings.GetOrientation();

		ScopedStyle viewportPadding(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		m_Visible = BeginPanel("Viewport");
		if (m_Visible) {
			UpdateBounds();
			m_ViewportFocused = ImGui::IsWindowFocused();
			m_ViewportHovered = ImGui::IsWindowHovered();
			if (m_ViewportHovered || m_ViewportFocused) Shortcuts::Activate(ShortcutScope::Viewport);
			Application::Get().GetImGuiLayer()->BlockEvents(!m_ViewportFocused && !m_ViewportHovered);

			const ViewportRect rect{ m_ViewportBounds[0], m_ViewportBounds[1] };
			m_Projection = ViewportProjection(editorCamera.GetViewMatrix(), editorCamera.GetProjection(), rect);
			m_Selection.Validate();

			DrawImage(framebuffer);
			HandleDragDrop();

			const bool editing = sceneState != SceneState::Play;
			// The click that confirms / cancels G / R / S must not also start a box or open a menu
			const bool modalThisFrame = m_Modal.IsActive();
			m_GameUI.Draw(m_Scene.get(), m_Selection, m_Projection, sceneState, m_Settings.ShowInterface, m_ViewportHovered, m_ViewportFocused);
			DrawTransformTools(gizmoOperation, sceneState);

			// Object / Sculpt / Pose / Weight Paint mode; in Sculpt mode the left button sculpts the active terrain,
			// in Pose mode it picks and poses bones, in Weight Paint it paints the active vertex group
			SculptSession& sculpt = SculptSession::Get();
			sculpt.Validate(editing, m_Selection.GetActive());
			// Ctrl+Tab: in and out of Pose mode (Blender)
			if (editing && m_ViewportHovered && !ImGui::GetIO().WantTextInput && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Tab, false) &&
				!m_PoseTool.IsBusy() && SculptSession::CanEnter(InteractionMode::Pose, m_Selection.GetActive()))
				sculpt.SetMode(sculpt.IsPosing() ? InteractionMode::Object : InteractionMode::Pose, m_Selection.GetActive());
			m_ModeSelector.Draw(sculpt, m_Scatter, m_Selection.GetActive(), rect, editing);
			if (sculpt.IsPosing()) {
				PoseSession& pose = PoseSession::Get();
				pose.Update();
				m_PoseBar.Draw(pose, rect, editing);
				const bool input = m_ViewportHovered && !modalThisFrame && !m_ModeSelector.IsOver() && !m_PoseBar.IsOver() &&
					!m_OverlayBar.IsOver() && !(m_Settings.ShowGizmos && m_NavigationGizmo.IsOver()) && !m_ContextMenu.IsOpen();
				m_PoseTool.Draw(pose, m_Projection, m_Settings.ShowGizmos ? gizmoOperation : GizmoOperation::None, input);
			}
			else m_PoseTool.Cancel(PoseSession::Get());
			if (sculpt.IsSculpting()) m_SculptTexture.Draw(sculpt, rect, editing);
			if (sculpt.IsSculpting() && m_Scene)
				m_Sculpt.Update(*m_Scene, m_Selection.GetActive(), sculpt, m_Projection, m_ViewportHovered && !modalThisFrame && !IsOverUI());
			else m_Sculpt.Finish(m_Scene.get(), sculpt);
			if (sculpt.IsScattering() && m_Scene) {
				// (what is painted while the physics runs would be thrown away)
				const bool paints = sceneState == SceneState::Edit;
				m_Scatter.Update(*m_Scene, m_Projection, paints && m_ViewportHovered && !modalThisFrame && !IsOverUI());
				m_Scatter.DrawPalette(*m_Scene, rect, paints);
			}
			else m_Scatter.Cancel();
			if (sculpt.IsWeightPainting()) {
				WeightPaintSession& weights = WeightPaintSession::Get();
				weights.Update();
				m_WeightPaint.Update(weights, m_Projection, m_ViewportHovered && !modalThisFrame && !IsOverUI());
			}
			else m_WeightPaint.Cancel(WeightPaintSession::Get());
			if (sculpt.IsHairCombing()) {
				HairCombSession& comb = HairCombSession::Get();
				comb.Update();
				m_HairComb.Update(comb, m_Projection, m_ViewportHovered && !modalThisFrame && !IsOverUI());
			}
			else m_HairComb.Cancel(HairCombSession::Get());
			if (sculpt.GetMode() == InteractionMode::EditArmature)
				m_ArmatureEdit.Update(m_Selection.GetActive(), m_Projection, editing && m_ViewportHovered && !modalThisFrame && !IsOverUI());
			else m_ArmatureEdit.Cancel();

			if (editing) DragSun(rect);

			// The points of a curve, the stops of a route
			if (editing && m_Scene && m_Settings.ShowGizmos && sculpt.GetMode() == InteractionMode::Object && !m_Modal.IsActive())
				m_CurveTool.Update(*m_Scene, m_Selection, m_Projection, m_Settings.Snap, m_ViewportHovered && !modalThisFrame && !m_ModeSelector.IsOver() &&
					!m_OverlayBar.IsOver() && !m_NavigationGizmo.IsOver() && !m_ContextMenu.IsOpen() && !m_GameUI.IsEditing() && !m_Gizmo.IsOver() && !m_BoxSelection.IsDragging());
			else m_CurveTool.Cancel();

			// How far a sound or a reverb zone reaches
			if (editing && m_Scene && m_Settings.ShowGizmos && sculpt.GetMode() == InteractionMode::Object && !m_Modal.IsActive())
				m_AudioReach.Update(*m_Scene, m_Selection, m_Projection, m_ViewportHovered && !modalThisFrame && !m_ModeSelector.IsOver() &&
					!m_OverlayBar.IsOver() && !m_NavigationGizmo.IsOver() && !m_ContextMenu.IsOpen() && !m_GameUI.IsEditing() && !m_Gizmo.IsOver() && !m_CurveTool.IsOver() && !m_BoxSelection.IsDragging());
			else m_AudioReach.Cancel();

			// The joint of the selected object. (Its limits count from how it is before it moves)
			if (editing && sceneState != SceneState::Simulate && m_Scene && m_Settings.ShowGizmos && sculpt.GetMode() == InteractionMode::Object && !m_Modal.IsActive())
				m_JointTool.Update(*m_Scene, m_Selection, m_Projection, m_ViewportHovered && !modalThisFrame && !m_ModeSelector.IsOver() &&
					!m_OverlayBar.IsOver() && !m_NavigationGizmo.IsOver() && !m_ContextMenu.IsOpen() && !m_GameUI.IsEditing() && !m_Gizmo.IsDragging() && !m_CurveTool.IsOver() && !m_AudioReach.IsOver() && !m_BoxSelection.IsDragging());
			else m_JointTool.Cancel();

			if (editing && m_Scene && m_Settings.ShowGizmos && sculpt.GetMode() == InteractionMode::Object && !m_Modal.IsActive())
				m_DecalTool.Update(*m_Scene, m_Selection, m_Projection, m_ViewportHovered && !modalThisFrame && !m_ModeSelector.IsOver() &&
					!m_OverlayBar.IsOver() && !m_NavigationGizmo.IsOver() && !m_ContextMenu.IsOpen() && !m_GameUI.IsEditing() && !m_Gizmo.IsDragging() && !m_CurveTool.IsOver() && !m_AudioReach.IsOver() && !m_JointTool.IsOver() && !m_BoxSelection.IsDragging());
			else m_DecalTool.Cancel();

			if (editing && sceneState != SceneState::Simulate && m_Scene && m_Settings.ShowGizmos && sculpt.GetMode() == InteractionMode::Object && !m_Modal.IsActive())
				m_CableTool.Update(*m_Scene, m_Selection, m_Projection, m_ViewportHovered && !modalThisFrame && !m_ModeSelector.IsOver() &&
					!m_OverlayBar.IsOver() && !m_NavigationGizmo.IsOver() && !m_ContextMenu.IsOpen() && !m_GameUI.IsEditing() && !m_Gizmo.IsDragging() && !m_CurveTool.IsOver() && !m_AudioReach.IsOver() && !m_BoxSelection.IsDragging());
			else m_CableTool.Cancel();

			// The mouse in the physics that runs. Asking for a gizmo (1 to 4) leaves it for the selection
			const bool simulating = sceneState == SceneState::Simulate && m_Scene && sculpt.GetMode() == InteractionMode::Object;
			if (simulating && gizmoOperation != m_LastGizmo && gizmoOperation != GizmoOperation::None) m_Hand.SetTool(PhysicsHandTool::Tool::Select);
			m_LastGizmo = gizmoOperation;
			if (m_Scene) m_Hand.Update(*m_Scene, m_Selection, m_Projection, simulating, toolbarPanel.IsPaused(), m_ViewportHovered && !modalThisFrame && !m_Modal.IsActive() && !m_ModeSelector.IsOver() &&
				!m_OverlayBar.IsOver() && !m_NavigationGizmo.IsOver() && !m_ContextMenu.IsOpen() && !m_GameUI.IsEditing() && !m_Gizmo.IsOver() && !m_CurveTool.IsOver() &&
				!m_AudioReach.IsOver() && !m_BoxSelection.IsDragging());

			if (editing && m_Settings.ShowGizmos) m_NavigationGizmo.Draw(editorCamera, rect, m_ViewportHovered);
			if (editing && m_Settings.ShowGizmos && m_Views) m_ViewMenu.Draw(editorCamera, *m_Views, rect, m_ModeSelector.GetBottom());
			else m_ViewMenu = {};
			if (m_OverlayBar.Draw(m_Settings, rect, editing) == ViewportBarAction::CameraToView && m_OnCameraToView) m_OnCameraToView();

			// Box selection: a left press on the image that no tool took
			const bool canBox = editing && m_ViewportHovered && !modalThisFrame && !m_Modal.IsActive() && !IsOverUI() && sculpt.GetMode() == InteractionMode::Object;
			m_BoxSelection.Update(rect, canBox && !m_Hand.TakesDrag());

			Entity active = m_Selection.GetActive();
			if (cameraPreviewFramebuffer && active && active.HasComponent<CameraComponent>())
				CameraPreviewOverlay::Draw(cameraPreviewFramebuffer, rect);

			if (editing) HandleContextMenu(modalThisFrame);
		}
		else {
			// Behind another tab: nothing of it answers to the mouse
			m_ViewportFocused = m_ViewportHovered = false;
			Application::Get().GetImGuiLayer()->BlockEvents(true);
		}
		EndPanel();

		// The floating toolbar goes on top of the viewport
		if (m_Visible) toolbarPanel.OnImGuiRender(sceneState, toolbarEnabled, m_ViewportBounds[0], m_ViewportSize);
	}

	void ViewportPanel::UpdateBounds() {
		const ImVec2 minRegion = ImGui::GetWindowContentRegionMin();
		const ImVec2 maxRegion = ImGui::GetWindowContentRegionMax();
		const ImVec2 offset = ImGui::GetWindowPos();
		m_ViewportBounds[0] = { minRegion.x + offset.x, minRegion.y + offset.y };
		m_ViewportBounds[1] = { maxRegion.x + offset.x, maxRegion.y + offset.y };
		const ImVec2 available = ImGui::GetContentRegionAvail();
		m_ViewportSize = { available.x, available.y };
	}

	void ViewportPanel::DrawImage(const Ref<Framebuffer>& framebuffer) {
		const uint64_t textureID = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan
			? VulkanSceneRenderer::Get().GetOutputTextureID()
			: framebuffer->GetColorAttachmentRendererID();
		if (textureID == 0) return;
		UI::Image(static_cast<uint32_t>(textureID), UI::Size(m_ViewportSize.x, m_ViewportSize.y), true);
	}

	// ============================================================================
	// TOOLS
	// ============================================================================

	bool ViewportPanel::IsTransforming() const {
		return m_Modal.IsActive() || m_Gizmo.IsDragging() || m_BoxSelection.IsDragging() || m_Sculpt.IsStroking() || m_Scatter.IsStroking() || m_PoseTool.IsBusy() || m_WeightPaint.IsStroking() || m_HairComb.IsStroking() || m_ArmatureEdit.IsDragging() || m_CurveTool.IsDragging() || m_AudioReach.IsDragging() || m_JointTool.IsDragging() || m_CableTool.IsDragging() || m_DecalTool.IsDragging();
	}

	bool ViewportPanel::IsOverUI() const {
		return m_Gizmo.IsOver() || (m_Settings.ShowGizmos && m_NavigationGizmo.IsOver()) || m_ViewMenu.IsOver() || m_OverlayBar.IsOver() || m_ModeSelector.IsOver() || (SculptSession::Get().IsSculpting() && m_SculptTexture.IsOver()) || (SculptSession::Get().IsScattering() && m_Scatter.IsOver()) || m_GameUI.IsEditing() || m_CurveTool.IsOver() || m_AudioReach.IsOver() || m_JointTool.IsOver() || m_CableTool.IsOver() || m_DecalTool.IsOver() || m_Hand.IsOver() || m_Hand.TakesClicks() ||
			(SculptSession::Get().IsPosing() && (m_PoseBar.IsOver() || m_PoseTool.IsOver())) ||
			m_ContextMenu.IsOpen();
	}

	void ViewportPanel::BeginModalTransform(ModalTransform::Mode mode) {
		if (m_Modal.IsActive() || m_Gizmo.IsDragging() || !m_Projection.GetRect().IsValid() || SculptSession::Get().GetMode() != InteractionMode::Object) return;
		m_Selection.Validate();
		m_Modal.Begin(mode, m_Selection, m_Projection, m_Pivot, m_Orientation);
	}

	void ViewportPanel::OpenAddMenu() {
		m_PendingAddMenu = true;
	}

	void ViewportPanel::DrawTransformTools(GizmoOperation operation, SceneState state) {
		// G / R / S owns the mouse while it runs
		if (m_Modal.IsActive()) {
			m_Gizmo.Draw(m_Selection, m_Projection, GizmoOperation::None, m_Pivot, m_Orientation, m_Settings.Snap);
			m_Modal.Update(m_Projection, m_Settings.Snap);
			return;
		}

		// UI elements are moved by the game UI overlay, not by the 3D gizmo
		Entity active = m_Selection.GetActive();
		const bool uiElement = active && active.HasComponent<UIElementComponent>();
		const bool otherMode = SculptSession::Get().GetMode() != InteractionMode::Object;   // Sculpt / Pose have their own tools
		const GizmoOperation shown = uiElement || state == SceneState::Play || !m_Settings.ShowGizmos || otherMode || m_CurveTool.HasPoint() || m_CurveTool.IsDrawing() || m_DecalTool.HidesGizmo() || m_CableTool.IsDragging() || m_Hand.HidesGizmo() ? GizmoOperation::None : operation;
		m_Gizmo.Draw(m_Selection, m_Projection, shown, m_Pivot, m_Orientation, m_Settings.Snap);
	}

	// Ctrl+L and the mouse: the hour of the World's sky, or up and down the way to the north
	void ViewportPanel::DragSun(const ViewportRect& rect) {
		World& world = World::Get();
		Graph::Node* sky = world.FindDaySky();
		const ImGuiIO& io = ImGui::GetIO();
		if (!sky || !m_ViewportHovered || io.WantTextInput || !io.KeyCtrl || !ImGui::IsKeyDown(ImGuiKey_L)) return;
		Graph::Pin *time = sky->FindInput("Time"), *north = sky->FindInput("North");
		if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
			time->DefaultValue = glm::vec4(DaySky::WrapHour(time->DefaultValue.x + io.MouseDelta.x * 0.01f));
			float turn = north->DefaultValue.x + io.MouseDelta.y * 0.25f;
			north->DefaultValue = glm::vec4(turn > 180.0f ? turn - 360.0f : turn < -180.0f ? turn + 360.0f : turn);
			world.GetGraph()->Touch();
		}
		const int minutes = static_cast<int>(time->DefaultValue.x * 60.0f);
		char text[64];
		std::snprintf(text, sizeof(text), "%02d:%02d   North %.0f deg", minutes / 60, minutes % 60, north->DefaultValue.x);
		const ImVec2 size = ImGui::CalcTextSize(text), at(rect.Min.x + (rect.Size().x - size.x) * 0.5f, rect.Max.y - 60.0f);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(ImVec2(at.x - 12.0f, at.y - 7.0f), ImVec2(at.x + size.x + 12.0f, at.y + size.y + 7.0f), IM_COL32(20, 20, 24, 225), 6.0f);
		dl->AddText(at, IM_COL32(255, 222, 110, 255), text);
	}

	void ViewportPanel::HandleContextMenu(bool modalThisFrame) {
		// Right click (short, no drag) on the image; not while a tool owns the mouse
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
			m_RightPressHere = m_ViewportHovered && !modalThisFrame && !m_Modal.IsActive() && (!IsOverUI() || (m_Hand.TakesClicks() && !m_Hand.IsOver())) && !m_Hand.IsHolding();
		if (m_RightPressHere && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
			const bool click = ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= 4.0f * 4.0f &&
				ImGui::GetIO().MouseDownDurationPrev[ImGuiMouseButton_Right] < kRightClickMaxSeconds;
			if (click) m_ContextMenu.Open(m_HoveredEntity, m_Selection, m_Projection, m_Scene.get());
			m_RightPressHere = false;
		}
		if (m_PendingAddMenu) {
			m_ContextMenu.Open({}, m_Selection, m_Projection, m_Scene.get());
			m_PendingAddMenu = false;
		}

		switch (m_ContextMenu.Draw(m_Scene, m_Selection, m_Operations)) {
			case ViewportCommand::Move:   BeginModalTransform(ModalTransform::Mode::Move); break;
			case ViewportCommand::Rotate: BeginModalTransform(ModalTransform::Mode::Rotate); break;
			case ViewportCommand::Scale:  BeginModalTransform(ModalTransform::Mode::Scale); break;
			case ViewportCommand::Focus:  if (m_OnFocus) m_OnFocus(); break;
			case ViewportCommand::None:   break;
		}
	}

	// ============================================================================
	// DRAG & DROP
	// ============================================================================

	void ViewportPanel::HandleDragDrop() {
		if (!ImGui::BeginDragDropTarget()) return;
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
			const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
			const std::string ext = data->Extension;
			const std::filesystem::path filePath = data->FilePath;

			auto call = [&](const PathCallback& callback) { if (callback) callback(filePath); };
			if (ext == ".lunex") call(m_OnSceneDrop);
			else if (SculptSession::Get().IsScattering()) m_Scatter.AddFile(filePath);
			else if (ext == ".lumesh") call(m_OnMeshAssetDrop);
			else if (ext == ".luprefab") call(m_OnPrefabDrop);
			else if (ext == ".lunature") call(m_OnNatureDrop);
			else if (ext == ".lusim") {
				if (m_Scene && m_OnSimulationDrop) m_OnSimulationDrop(filePath, SurfacePick::PickOrGround(*m_Scene, m_Projection, ToVec2(ImGui::GetMousePos()), 0.0f));
			}
			else if (ext == ".luhair") {
				// The mesh under the mouse, or the selected one; of some hair, the one it grows on
				const auto hostOf = [](Entity e) {
					if (e && e.HasComponent<HairComponent>()) e = e.GetScene()->GetParent(e);
					return e && e.HasComponent<MeshComponent>() ? e : Entity{};
				};
				Entity host = hostOf(m_HoveredEntity);
				if (!host) host = hostOf(m_Selection.GetActive());
				if (m_OnHairDrop) m_OnHairDrop(filePath, host);
			}
			else if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) {
				if (m_Scene) {
					Entity source = m_Scene->CreateEntity(filePath.stem().string());
					source.AddComponent<AudioSourceComponent>().Source = AudioAsset::MakeRelative(filePath);
					m_Selection.Select(source);
				}
			}
			else if (MeshImporter::IsSupported(filePath)) call(m_OnModelDrop);
			else LNX_LOG_WARN("Unsupported file type dropped on viewport: {0}", ext);
		}
		ImGui::EndDragDropTarget();
	}

} // namespace Lunex
