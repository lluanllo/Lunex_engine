/**
 * @file ViewportPanel.cpp
 * @brief Viewport Panel - Main 3D/2D scene viewport with gizmos
 * 
 * Features:
 * - Main scene framebuffer display
 * - ImGuizmo transform manipulation
 * - Multi-selection gizmo with pivot point modes (Blender-style)
 * - Transform orientation: Global / Local
 * - Drag & drop for scenes, models, prefabs
 * - Camera preview overlay for selected cameras
 * - Toolbar integration
 */

#include "ViewportPanel.h"

#include <algorithm>
#include "ContentBrowserPanel.h"
#include "AnimationEditorPanel.h"
#include "Core/Application.h"
#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Core/Input.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"
#include "Audio/AudioAsset.h"
#include "Math/Math.h"
#include "Assets/Mesh/MeshImporter.h"
#include "Asset/Prefab.h"
#include "Log/Log.h"

// Lunex UI Framework
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"

#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/gtc/type_ptr.hpp>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>

namespace Lunex {
	extern const std::filesystem::path g_AssetPath;

	// ============================================================================
	// VIEWPORT STYLE CONSTANTS
	// ============================================================================
	
	namespace ViewportStyle {
		// Camera preview
		constexpr float PreviewPadding = 16.0f;
		constexpr float ShadowOffset = 4.0f;
		constexpr float ShadowBlur = 8.0f;
		
		inline UI::Color ShadowColor()    { return UI::Color(0.0f, 0.0f, 0.0f, 0.40f); }
		inline UI::Color BorderColor()    { return UI::Color(0.257f, 0.257f, 0.257f, 0.60f); }
	}

	// ============================================================================
	// MAIN RENDER
	// ============================================================================

	void ViewportPanel::OnImGuiRender(
		Ref<Framebuffer> framebuffer, 
		Ref<Framebuffer> cameraPreviewFramebuffer,
		SceneHierarchyPanel& hierarchyPanel,
		EditorCamera& editorCamera, 
		Entity selectedEntity, 
		int gizmoType,
		ToolbarPanel& toolbarPanel, 
		SceneState sceneState, 
		bool toolbarEnabled,
		GizmoSettingsPanel& gizmoSettings) 
	{
		using namespace UI;

		// Viewport window with no padding for full framebuffer coverage
		ScopedStyle viewportPadding(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		
		if (BeginPanel("Viewport")) {
			// Calculate viewport bounds
			auto viewportMinRegion = ImGui::GetWindowContentRegionMin();
			auto viewportMaxRegion = ImGui::GetWindowContentRegionMax();
			auto viewportOffset = ImGui::GetWindowPos();
			
			m_ViewportBounds[0] = { 
				viewportMinRegion.x + viewportOffset.x, 
				viewportMinRegion.y + viewportOffset.y 
			};
			m_ViewportBounds[1] = { 
				viewportMaxRegion.x + viewportOffset.x, 
				viewportMaxRegion.y + viewportOffset.y 
			};

			// Focus & hover state
			m_ViewportFocused = ImGui::IsWindowFocused();
			m_ViewportHovered = ImGui::IsWindowHovered();
			Application::Get().GetImGuiLayer()->BlockEvents(!m_ViewportFocused && !m_ViewportHovered);

			// Viewport size
			ImVec2 viewportPanelSize = ImGui::GetContentRegionAvail();
			m_ViewportSize = { viewportPanelSize.x, viewportPanelSize.y };

			// Render framebuffer image
			RenderFramebufferImage(framebuffer);

			// Handle drag & drop
			HandleDragDrop();

			// In-game interface
			RenderGameUI(hierarchyPanel, selectedEntity, sceneState);

			// Animation editor joints (clickable) + bone gizmo
			auto* boneEditor = AnimationEditorPanel::GetActive();
			if (boneEditor) {
				boneEditor->DrawJointOverlay(editorCamera.GetViewMatrix(), editorCamera.GetProjection(),
					m_ViewportBounds[0], m_ViewportBounds[1]);
			}

			// Render gizmos (multi-selection aware)
			const auto& selectedEntities = hierarchyPanel.GetSelectedEntities();
			if (boneEditor && boneEditor->WantsBoneGizmo()) {
				RenderGizmos(hierarchyPanel, editorCamera, gizmoType == -1 ? ImGuizmo::ROTATE : gizmoType, gizmoSettings);
			}
			else if (!selectedEntities.empty() && gizmoType != -1 && !(selectedEntity && selectedEntity.HasComponent<UIElementComponent>())) {
				RenderGizmos(hierarchyPanel, editorCamera, gizmoType, gizmoSettings);
			}
			else {
				m_GizmoWasUsing = false;
			}

			// Navigation gizmo (edit / simulate)
			if (sceneState != SceneState::Play) RenderNavigationGizmo(editorCamera);
			else m_OverNavGizmo = false;

			// Camera preview overlay
			if (cameraPreviewFramebuffer && selectedEntity && selectedEntity.HasComponent<CameraComponent>()) {
				RenderCameraPreview(cameraPreviewFramebuffer, selectedEntity);
			}
		}
		EndPanel();

		// Render floating toolbar AFTER viewport (on top)
		toolbarPanel.OnImGuiRender(sceneState, toolbarEnabled, m_ViewportBounds[0], m_ViewportSize);
	}

	// ============================================================================
	// FRAMEBUFFER IMAGE
	// ============================================================================

	void ViewportPanel::RenderFramebufferImage(Ref<Framebuffer> framebuffer) {
		using namespace UI;
		
		uint64_t textureID = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan
			? VulkanSceneRenderer::Get().GetOutputTextureID()
			: framebuffer->GetColorAttachmentRendererID();
		if (textureID == 0) return;
		Image(static_cast<uint32_t>(textureID), Size(m_ViewportSize.x, m_ViewportSize.y), true);
	}

	// ============================================================================
	// GAME UI
	// ============================================================================

	void ViewportPanel::RenderGameUI(SceneHierarchyPanel& hierarchyPanel, Entity selectedEntity, SceneState sceneState) {
		m_EditingUI = false;
		if (!m_Scene || (sceneState == SceneState::Edit && !ShowGameUI)) return;
		const bool play = sceneState == SceneState::Play;
		const bool editing = !play && selectedEntity && selectedEntity.HasComponent<UIElementComponent>();
		UISystem::Render(*m_Scene, ImGui::GetWindowDrawList(), glm::vec2(m_ViewportBounds[0]), m_ViewportSize, play && m_ViewportHovered,
			editing ? static_cast<uint32_t>(selectedEntity) : 0xFFFFFFFFu);
		if (!editing) { m_UIDrag = 0; return; }

		// While a UI element is selected: click selects elements, drag moves them, the corner resizes
		const float scale = std::max(std::min(m_ViewportSize.x / UISystem::kReferenceWidth, m_ViewportSize.y / UISystem::kReferenceHeight), 1e-4f);
		const ImVec2 mouse = ImGui::GetMousePos();
		auto& element = selectedEntity.GetComponent<UIElementComponent>();
		const glm::vec4 r = element.Rect;
		const ImVec2 corner(r.x + r.z, r.y + r.w);
		ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(corner.x - 5, corner.y - 5), ImVec2(corner.x + 5, corner.y + 5), IM_COL32(255, 150, 30, 255));
		const bool onCorner = std::abs(mouse.x - corner.x) < 9.0f && std::abs(mouse.y - corner.y) < 9.0f;
		const bool inside = mouse.x >= r.x && mouse.y >= r.y && mouse.x <= corner.x && mouse.y <= corner.y;
		if (m_ViewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (onCorner) m_UIDrag = 2;
			else {
				Entity picked = UISystem::Pick(*m_Scene, { mouse.x, mouse.y });
				if (picked && picked != selectedEntity) { hierarchyPanel.SetSelectedEntity(picked); m_UIDrag = 1; }
				else if (inside) m_UIDrag = 1;
			}
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_UIDrag = 0;
		m_EditingUI = m_UIDrag != 0 || onCorner || inside;
		if (m_UIDrag && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
			const ImVec2 d = ImGui::GetIO().MouseDelta;
			const glm::vec2 delta(d.x / scale, d.y / scale);
			const bool stretch = element.Anchor == UIElementComponent::AnchorPreset::Stretch;
			if (m_UIDrag == 1) { element.Position += delta; if (stretch) element.Size -= delta; }
			else if (stretch) element.Size -= delta;
			else {
				// The anchored side stays: anchors at the center / right move twice as much
				const int a = static_cast<int>(element.Anchor);
				const float ax = (a % 3) * 0.5f, ay = (a / 3) * 0.5f;
				element.Size = glm::max(element.Size + delta, glm::vec2(4.0f));
				element.Position += delta * glm::vec2(ax, ay);
			}
		}
	}

	// ============================================================================
	// DRAG & DROP HANDLING
	// ============================================================================

	void ViewportPanel::HandleDragDrop() {
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				ContentBrowserPayload* data = (ContentBrowserPayload*)payload->Data;
				std::string ext = data->Extension;
				std::filesystem::path filePath = data->FilePath;

				// Scene files (.lunex)
				if (ext == ".lunex") {
					if (m_OnSceneDropCallback) {
						m_OnSceneDropCallback(filePath);
					}
				}
				// MeshAsset files (.lumesh) - create entity directly
				else if (ext == ".lumesh") {
					if (m_OnMeshAssetDropCallback) {
						m_OnMeshAssetDropCallback(filePath);
					}
				}
				// Prefab files (.luprefab) - instantiate prefab
				else if (ext == ".luprefab") {
					if (m_OnPrefabDropCallback) {
						m_OnPrefabDropCallback(filePath);
					}
				}
				else if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) {
					if (m_Scene) {
						Entity source = m_Scene->CreateEntity(std::filesystem::path(filePath).stem().string());
						source.AddComponent<AudioSourceComponent>().Source = AudioAsset::MakeRelative(filePath);
					}
				}
				// 3D model files - open import modal
				else if (MeshImporter::IsSupported(filePath)) {
					if (m_OnModelDropCallback) {
						m_OnModelDropCallback(filePath);
					}
				}
				else {
					LNX_LOG_WARN("Unsupported file type dropped on viewport: {0}", ext);
				}
			}
			ImGui::EndDragDropTarget();
		}
	}

	// ============================================================================
	// GIZMOS - Multi-selection with Pivot Point & Orientation support
	// ============================================================================

	void ViewportPanel::RenderGizmos(
		SceneHierarchyPanel& hierarchyPanel,
		const EditorCamera& editorCamera,
		int gizmoType,
		GizmoSettingsPanel& gizmoSettings)
	{
		// Animation editor: the gizmo poses the selected bone instead of the entity
		if (auto* animEditor = AnimationEditorPanel::GetActive(); animEditor && animEditor->WantsBoneGizmo()) {
			animEditor->DrawBoneGizmo(editorCamera.GetViewMatrix(), editorCamera.GetProjection(), gizmoType,
				m_ViewportBounds[0], m_ViewportBounds[1]);
			return;
		}

		const auto& selectedEntities = hierarchyPanel.GetSelectedEntities();
		if (selectedEntities.empty()) return;

		ImGuizmo::SetOrthographic(false);
		ImGuizmo::SetDrawlist();

		ImGuizmo::SetRect(
			m_ViewportBounds[0].x, 
			m_ViewportBounds[0].y,
			m_ViewportBounds[1].x - m_ViewportBounds[0].x,
			m_ViewportBounds[1].y - m_ViewportBounds[0].y
		);

		// Camera matrices
		const glm::mat4& cameraProjection = editorCamera.GetProjection();
		glm::mat4 cameraView = editorCamera.GetViewMatrix();

		// Snapping
		bool snap = Input::IsKeyPressed(Key::LeftControl);
		float snapValue = (gizmoType == ImGuizmo::OPERATION::ROTATE) ? 45.0f : 0.5f;
		float snapValues[3] = { snapValue, snapValue, snapValue };

		PivotPoint pivotMode = gizmoSettings.GetPivotPoint();
		TransformOrientation orientMode = gizmoSettings.GetOrientation();

		// ========================================================================
		// INDIVIDUAL ORIGINS MODE: Each object gets its own gizmo
		// ========================================================================
		if (pivotMode == PivotPoint::IndividualOrigins && selectedEntities.size() > 1) {
			Entity activeEntity = hierarchyPanel.GetActiveEntity();
			if (!activeEntity || !activeEntity.HasComponent<TransformComponent>()) {
				activeEntity = *selectedEntities.begin();
			}

			for (auto entity : selectedEntities) {
				if (!entity.HasComponent<TransformComponent>()) continue;

				auto& tc = entity.GetComponent<TransformComponent>();
				glm::mat4 transform = tc.GetTransform();

				ImGuizmo::MODE mode = (orientMode == TransformOrientation::Local) 
					? ImGuizmo::LOCAL : ImGuizmo::WORLD;

				if (entity == activeEntity) {
					ImGuizmo::Manipulate(
						glm::value_ptr(cameraView),
						glm::value_ptr(cameraProjection),
						(ImGuizmo::OPERATION)gizmoType,
						mode,
						glm::value_ptr(transform),
						nullptr,
						snap ? snapValues : nullptr
					);

					if (ImGuizmo::IsUsing()) {
						glm::vec3 newTranslation, newRotation, newScale;
						Math::DecomposeTransform(transform, newTranslation, newRotation, newScale);

						const glm::vec3 deltaTranslation = newTranslation - tc.Translation;
						// Rotation delta as a quaternion (adding Euler angles is wrong for
						// anything but single-axis rotations)
						const glm::quat oldRot = glm::quat(tc.Rotation);
						const glm::quat newRot = glm::quat(newRotation);
						const glm::quat worldDelta = newRot * glm::inverse(oldRot);
						const glm::quat localDelta = glm::inverse(oldRot) * newRot;
						// Scale is multiplicative
						const glm::vec3 scaleRatio = newScale / glm::max(glm::abs(tc.Scale), glm::vec3(1e-6f)) * glm::sign(tc.Scale + glm::vec3(1e-12f));

						tc.Translation = newTranslation;
						tc.Rotation = newRotation;
						tc.Scale = newScale;

						for (auto otherEntity : selectedEntities) {
							if (otherEntity == entity) continue;
							if (!otherEntity.HasComponent<TransformComponent>()) continue;

							auto& otherTc = otherEntity.GetComponent<TransformComponent>();

							if (gizmoType == ImGuizmo::OPERATION::TRANSLATE) {
								otherTc.Translation += deltaTranslation;
							}
							else if (gizmoType == ImGuizmo::OPERATION::ROTATE) {
								// Each object rotates about its OWN origin, in world or local axes
								glm::quat q = glm::quat(otherTc.Rotation);
								q = (orientMode == TransformOrientation::Local) ? q * localDelta : worldDelta * q;
								otherTc.Rotation = glm::eulerAngles(glm::normalize(q));
							}
							else if (gizmoType == ImGuizmo::OPERATION::SCALE) {
								otherTc.Scale *= scaleRatio;
							}
						}
					}
				}
				else {
					// Mark the other pivots so it's visible that each one transforms in place
					glm::vec4 clip = cameraProjection * cameraView * glm::vec4(tc.Translation, 1.0f);
					if (clip.w > 0.0f) {
						glm::vec2 ndc = glm::vec2(clip) / clip.w;
						ImVec2 p(
							m_ViewportBounds[0].x + (ndc.x * 0.5f + 0.5f) * (m_ViewportBounds[1].x - m_ViewportBounds[0].x),
							m_ViewportBounds[0].y + (1.0f - (ndc.y * 0.5f + 0.5f)) * (m_ViewportBounds[1].y - m_ViewportBounds[0].y));
						ImDrawList* dl = ImGui::GetWindowDrawList();
						dl->AddCircleFilled(p, 5.0f, IM_COL32(20, 20, 20, 200));
						dl->AddCircleFilled(p, 3.5f, IM_COL32(217, 130, 43, 255));
					}
				}
			}
			return;
		}

		// ========================================================================
		// For single selection, just use the entity's own transform
		// ========================================================================
		if (selectedEntities.size() == 1) {
			Entity entity = *selectedEntities.begin();
			if (!entity.HasComponent<TransformComponent>()) return;

			auto& tc = entity.GetComponent<TransformComponent>();
			glm::mat4 transform = tc.GetTransform();

			ImGuizmo::MODE mode = (orientMode == TransformOrientation::Local) 
				? ImGuizmo::LOCAL : ImGuizmo::WORLD;

			ImGuizmo::Manipulate(
				glm::value_ptr(cameraView),
				glm::value_ptr(cameraProjection),
				(ImGuizmo::OPERATION)gizmoType,
				mode,
				glm::value_ptr(transform),
				nullptr,
				snap ? snapValues : nullptr
			);

			if (ImGuizmo::IsUsing()) {
				glm::vec3 translation, rotation, scale;
				Math::DecomposeTransform(transform, translation, rotation, scale);

				glm::vec3 deltaRotation = rotation - tc.Rotation;
				tc.Translation = translation;
				tc.Rotation += deltaRotation;
				tc.Scale = scale;
			}
			return;
		}

		// ========================================================================
		// MULTI-SELECTION: Shared pivot gizmo
		// ========================================================================

		// Get orientation from active entity for Local mode
		Entity activeEntity = hierarchyPanel.GetActiveEntity();

		// Build the pivot transform that ImGuizmo will display and manipulate.
		// CRITICAL: When already dragging, we must give ImGuizmo the SAME base
		// transform that it returned last frame (m_GizmoPreviousTransform),
		// otherwise the gizmo "resets" every frame causing trembling.
		glm::mat4 pivotTransform;
		if (m_GizmoWasUsing) {
			// While dragging: feed back the previous output so ImGuizmo 
			// sees continuity
			pivotTransform = m_GizmoPreviousTransform;
		}
		else {
			// Not dragging: compute fresh from live entity positions
			glm::vec3 livePivotPosition;
			switch (pivotMode) {
				case PivotPoint::ActiveElement:
					livePivotPosition = hierarchyPanel.CalculateActiveElementPosition();
					break;
				case PivotPoint::BoundingBox:
					livePivotPosition = hierarchyPanel.CalculateBoundingBoxCenter();
					break;
				case PivotPoint::MedianPoint:
				default:
					livePivotPosition = hierarchyPanel.CalculateMedianPoint();
					break;
			}

			if (orientMode == TransformOrientation::Local && activeEntity && activeEntity.HasComponent<TransformComponent>()) {
				auto& activeTc = activeEntity.GetComponent<TransformComponent>();
				glm::mat4 rotation = glm::toMat4(glm::quat(activeTc.Rotation));
				pivotTransform = glm::translate(glm::mat4(1.0f), livePivotPosition) * rotation;
			}
			else {
				pivotTransform = glm::translate(glm::mat4(1.0f), livePivotPosition);
			}
		}

		ImGuizmo::MODE imguizmoMode = (orientMode == TransformOrientation::Local) 
			? ImGuizmo::LOCAL : ImGuizmo::WORLD;

		glm::mat4 manipulatedTransform = pivotTransform;

		ImGuizmo::Manipulate(
			glm::value_ptr(cameraView),
			glm::value_ptr(cameraProjection),
			(ImGuizmo::OPERATION)gizmoType,
			imguizmoMode,
			glm::value_ptr(manipulatedTransform),
			nullptr,
			snap ? snapValues : nullptr
		);

		bool isUsing = ImGuizmo::IsUsing();

		if (isUsing) {
			if (!m_GizmoWasUsing) {
				// Gizmo just started being used - cache everything

				// Compute the live pivot position at drag start
				glm::vec3 livePivotPosition;
				switch (pivotMode) {
					case PivotPoint::ActiveElement:
						livePivotPosition = hierarchyPanel.CalculateActiveElementPosition();
						break;
					case PivotPoint::BoundingBox:
						livePivotPosition = hierarchyPanel.CalculateBoundingBoxCenter();
						break;
					case PivotPoint::MedianPoint:
					default:
						livePivotPosition = hierarchyPanel.CalculateMedianPoint();
						break;
				}
				m_GizmoCachedPivot = livePivotPosition;

				// Cache initial per-entity transforms
				m_GizmoInitialEntityTranslations.clear();
				m_GizmoInitialEntityRotations.clear();
				for (auto entity : selectedEntities) {
					if (!entity.HasComponent<TransformComponent>()) continue;
					auto& tc = entity.GetComponent<TransformComponent>();
					entt::entity handle = (entt::entity)entity;
					m_GizmoInitialEntityTranslations[handle] = tc.Translation;
					m_GizmoInitialEntityRotations[handle] = tc.Rotation;
				}

				// The pivotTransform was already set correctly above (not-dragging branch)
				m_GizmoInitialPivotTransform = pivotTransform;
				m_GizmoPreviousTransform = pivotTransform;
				m_GizmoWasUsing = true;
			}

			if (gizmoType == ImGuizmo::OPERATION::TRANSLATE) {
				glm::vec3 prevTranslation, prevRotation, prevScale;
				Math::DecomposeTransform(m_GizmoPreviousTransform, prevTranslation, prevRotation, prevScale);

				glm::vec3 newTranslation, newRotation, newScale;
				Math::DecomposeTransform(manipulatedTransform, newTranslation, newRotation, newScale);

				glm::vec3 deltaTranslation = newTranslation - prevTranslation;

				for (auto entity : selectedEntities) {
					if (!entity.HasComponent<TransformComponent>()) continue;
					auto& tc = entity.GetComponent<TransformComponent>();
					tc.Translation += deltaTranslation;
				}

				// Update cached pivot to follow the translation
				m_GizmoCachedPivot += deltaTranslation;
				
				// Also update initial translations so rotation doesn't drift after translate
				for (auto& [handle, pos] : m_GizmoInitialEntityTranslations) {
					pos += deltaTranslation;
				}
			}
			else if (gizmoType == ImGuizmo::OPERATION::ROTATE) {
				// Compute the TOTAL rotation delta from drag start to current frame.
				// This avoids accumulating per-frame Euler angle errors.
				glm::mat3 initialRot3 = glm::mat3(m_GizmoInitialPivotTransform);
				glm::mat3 currentRot3 = glm::mat3(manipulatedTransform);

				// Normalize columns to remove any scale
				for (int i = 0; i < 3; i++) {
					initialRot3[i] = glm::normalize(initialRot3[i]);
					currentRot3[i] = glm::normalize(currentRot3[i]);
				}

				glm::quat initialQuat = glm::quat_cast(initialRot3);
				glm::quat currentQuat = glm::quat_cast(currentRot3);
				glm::quat totalDeltaQuat = glm::normalize(currentQuat * glm::inverse(initialQuat));

				for (auto entity : selectedEntities) {
					if (!entity.HasComponent<TransformComponent>()) continue;
					auto& tc = entity.GetComponent<TransformComponent>();
					entt::entity handle = (entt::entity)entity;

					// Get initial state from cache
					glm::vec3 initialPos = m_GizmoInitialEntityTranslations[handle];
					glm::vec3 initialRot = m_GizmoInitialEntityRotations[handle];

					// Rotate position around the cached pivot from initial position
					glm::vec3 relativePos = initialPos - m_GizmoCachedPivot;
					glm::vec3 rotatedPos = totalDeltaQuat * relativePos;
					tc.Translation = m_GizmoCachedPivot + rotatedPos;

					// Apply total rotation delta to the initial entity rotation
					glm::quat initialEntityQuat = glm::quat(initialRot);
					glm::quat newEntityQuat = totalDeltaQuat * initialEntityQuat;
					
					// Convert back to euler angles - safe because we compute from
					// initial state each frame rather than accumulating
					glm::vec3 newEuler = glm::eulerAngles(newEntityQuat);
					
					// Keep the euler angles continuous with the initial rotation
					for (int i = 0; i < 3; i++) {
						float diff = newEuler[i] - initialRot[i];
						if (diff > glm::pi<float>()) newEuler[i] -= glm::two_pi<float>();
						else if (diff < -glm::pi<float>()) newEuler[i] += glm::two_pi<float>();
					}
					
					tc.Rotation = newEuler;
				}
			}
			else if (gizmoType == ImGuizmo::OPERATION::SCALE) {
				glm::vec3 prevTranslation, prevRotation, prevScale;
				Math::DecomposeTransform(m_GizmoPreviousTransform, prevTranslation, prevRotation, prevScale);

				glm::vec3 newTranslation, newRotation, newScale;
				Math::DecomposeTransform(manipulatedTransform, newTranslation, newRotation, newScale);

				glm::vec3 deltaScale = newScale / prevScale;

				for (int i = 0; i < 3; i++) {
					if (std::abs(prevScale[i]) < 0.0001f) deltaScale[i] = 1.0f;
					deltaScale[i] = glm::clamp(deltaScale[i], 0.01f, 100.0f);
				}

				for (auto entity : selectedEntities) {
					if (!entity.HasComponent<TransformComponent>()) continue;
					auto& tc = entity.GetComponent<TransformComponent>();

					glm::vec3 relativePos = tc.Translation - m_GizmoCachedPivot;
					tc.Translation = m_GizmoCachedPivot + relativePos * deltaScale;

					tc.Scale *= deltaScale;
				}
			}

			// Update previous transform for next frame
			m_GizmoPreviousTransform = manipulatedTransform;
		}
		else {
			if (m_GizmoWasUsing) {
				// Clean up cached state
				m_GizmoInitialEntityTranslations.clear();
				m_GizmoInitialEntityRotations.clear();
			}
			m_GizmoWasUsing = false;
		}
	}

	// ============================================================================
	// CAMERA PREVIEW OVERLAY
	// ============================================================================

	// ============================================================================
	// NAVIGATION GIZMO (Blender)
	// ============================================================================

	void ViewportPanel::RenderNavigationGizmo(EditorCamera& camera) {
		using VA = EditorCamera::ViewAxis;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float R = 46.0f;
		const ImVec2 c(m_ViewportBounds[1].x - R - 22.0f, m_ViewportBounds[0].y + R + 22.0f);
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const float md = std::sqrt((mouse.x - c.x) * (mouse.x - c.x) + (mouse.y - c.y) * (mouse.y - c.y));
		const bool overCircle = m_ViewportHovered && md < R + 12.0f;

		// Axes in view space
		const glm::mat3 view = glm::mat3(camera.GetViewMatrix());
		struct Axis { glm::vec3 Dir; ImU32 Color; const char* Label; VA View; bool Positive; ImVec2 Pos; float Depth; };
		const ImU32 colX = IM_COL32(255, 54, 83, 255), colY = IM_COL32(139, 220, 0, 255), colZ = IM_COL32(40, 144, 255, 255);
		Axis axes[6] = {
			{ { 1, 0, 0 }, colX, "X", VA::Right, true },  { { -1, 0, 0 }, colX, "", VA::Left, false },
			{ { 0, 1, 0 }, colY, "Y", VA::Top, true },    { { 0, -1, 0 }, colY, "", VA::Bottom, false },
			{ { 0, 0, 1 }, colZ, "Z", VA::Front, true },  { { 0, 0, -1 }, colZ, "", VA::Back, false },
		};
		for (auto& a : axes) {
			const glm::vec3 v = view * a.Dir;
			a.Pos = ImVec2(c.x + v.x * R * 0.78f, c.y - v.y * R * 0.78f);
			a.Depth = v.z;
		}
		// Hovered bubble (front-most wins)
		int hovered = -1;
		float bestDepth = -10.0f;
		for (int i = 0; i < 6; i++) {
			const float dx = mouse.x - axes[i].Pos.x, dy = mouse.y - axes[i].Pos.y;
			if (m_ViewportHovered && dx * dx + dy * dy < 11.0f * 11.0f && axes[i].Depth > bestDepth) { hovered = i; bestDepth = axes[i].Depth; }
		}

		// Background disc while hovered / dragging
		if (overCircle || m_NavDragging) dl->AddCircleFilled(c, R + 12.0f, IM_COL32(255, 255, 255, 28), 48);

		// Back to front
		int order[6] = { 0, 1, 2, 3, 4, 5 };
		std::sort(order, order + 6, [&](int a, int b) { return axes[a].Depth < axes[b].Depth; });
		for (int k = 0; k < 6; k++) {
			const Axis& a = axes[order[k]];
			const bool hot = hovered == order[k];
			if (a.Positive) {
				dl->AddLine(c, a.Pos, a.Color, 2.5f);
				dl->AddCircleFilled(a.Pos, 10.0f, a.Color, 24);
				if (hot) dl->AddCircle(a.Pos, 11.0f, IM_COL32(255, 255, 255, 255), 24, 2.0f);
				const ImVec2 ts = ImGui::CalcTextSize(a.Label);
				dl->AddText(ImVec2(a.Pos.x - ts.x * 0.5f, a.Pos.y - ts.y * 0.5f), IM_COL32(20, 20, 20, 255), a.Label);
			}
			else {
				const ImU32 dim = (a.Color & 0x00FFFFFF) | 0x70000000;
				dl->AddCircleFilled(a.Pos, 9.0f, hot ? a.Color : dim, 24);
				dl->AddCircle(a.Pos, 9.0f, a.Color, 24, 1.5f);
				if (hot) {
					const char* neg = order[k] == 1 ? "-X" : order[k] == 3 ? "-Y" : "-Z";
					const ImVec2 ts = ImGui::CalcTextSize(neg);
					dl->AddText(ImVec2(a.Pos.x - ts.x * 0.5f, a.Pos.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), neg);
				}
			}
		}

		// Perspective / orthographic toggle under the gizmo
		const ImVec2 bc(c.x, c.y + R + 34.0f);
		const float bd = std::sqrt((mouse.x - bc.x) * (mouse.x - bc.x) + (mouse.y - bc.y) * (mouse.y - bc.y));
		const bool overButton = m_ViewportHovered && bd < 14.0f;
		dl->AddCircleFilled(bc, 14.0f, overButton ? IM_COL32(90, 90, 90, 230) : IM_COL32(50, 50, 50, 200), 24);
		if (camera.IsOrthographic()) {
			dl->AddRect(ImVec2(bc.x - 6, bc.y - 6), ImVec2(bc.x + 6, bc.y + 6), IM_COL32(230, 230, 230, 255), 0.0f, 0, 1.5f);
		}
		else {
			dl->AddQuad(ImVec2(bc.x - 4, bc.y - 6), ImVec2(bc.x + 4, bc.y - 6), ImVec2(bc.x + 7, bc.y + 6), ImVec2(bc.x - 7, bc.y + 6), IM_COL32(230, 230, 230, 255), 1.5f);
		}
		if (overButton) ImGui::SetTooltip(camera.IsOrthographic() ? "Switch to perspective (Numpad 5)" : "Switch to orthographic (Numpad 5)");

		// View name (top left, like Blender)
		dl->AddText(ImVec2(m_ViewportBounds[0].x + 56.0f, m_ViewportBounds[0].y + 10.0f), IM_COL32(230, 230, 230, 200), camera.GetViewName());

		// Interaction
		m_OverNavGizmo = overCircle || overButton || m_NavDragging;
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && overButton) camera.ToggleOrthographic();
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && overCircle) m_NavDragging = true;
		if (m_NavDragging) {
			const ImVec2 delta = ImGui::GetIO().MouseDelta;
			if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f) && (delta.x != 0.0f || delta.y != 0.0f))
				camera.Orbit(delta.x * 0.01f, delta.y * 0.01f);
			if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
				// A click (no drag) on a bubble snaps to that axis view
				if (hovered >= 0 && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left, 3.0f)) camera.SnapToAxis(axes[hovered].View);
				m_NavDragging = false;
			}
		}
	}

	void ViewportPanel::RenderCameraPreview(Ref<Framebuffer> previewFramebuffer, Entity selectedEntity) {
		using namespace UI;

		// Get framebuffer dimensions
		auto spec = previewFramebuffer->GetSpecification();
		float previewWidth = static_cast<float>(spec.Width);
		float previewHeight = static_cast<float>(spec.Height);
		
		// Position: bottom-right corner
		ImVec2 previewPos = ImVec2(
			m_ViewportBounds[1].x - previewWidth - ViewportStyle::PreviewPadding,
			m_ViewportBounds[1].y - previewHeight - ViewportStyle::PreviewPadding
		);
		
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		
		// Shadow
		ImVec2 shadowMin = ImVec2(
			previewPos.x + ViewportStyle::ShadowOffset, 
			previewPos.y + ViewportStyle::ShadowOffset
		);
		ImVec2 shadowMax = ImVec2(
			previewPos.x + previewWidth + ViewportStyle::ShadowOffset + ViewportStyle::ShadowBlur, 
			previewPos.y + previewHeight + ViewportStyle::ShadowOffset + ViewportStyle::ShadowBlur
		);
		drawList->AddRectFilled(shadowMin, shadowMax, ViewportStyle::ShadowColor().ToImU32(), 6.0f);
		
		// Preview image
		uint64_t textureID = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan
			? VulkanSceneRenderer::Get().GetOutputTextureID(1)
			: previewFramebuffer->GetColorAttachmentRendererID();
		ImVec2 imageMin = previewPos;
		ImVec2 imageMax = ImVec2(previewPos.x + previewWidth, previewPos.y + previewHeight);
		
		if (textureID != 0) {
			drawList->AddImage(
				reinterpret_cast<void*>(textureID),
				imageMin,
				imageMax,
				ImVec2(0, 1), ImVec2(1, 0)  // Flip Y for OpenGL
			);
		}
		
		// Border
		drawList->AddRect(imageMin, imageMax, ViewportStyle::BorderColor().ToImU32(), 0.0f, 0, 1.0f);
	}

} // namespace Lunex