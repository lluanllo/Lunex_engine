/**
 * @file OutlinePreferencesPanel.cpp
 * @brief Outline & Collider Preferences Panel Implementation
 */

#include "stpch.h"
#include "OutlinePreferencesPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "Renderer/Outline/OutlineRenderer.h"

#include <imgui.h>

namespace Lunex {

	void OutlinePreferencesPanel::OnImGuiRender() {
		if (!m_Open) return;

		using namespace UI;

		ImGui::SetNextWindowSize(ImVec2(420, 520), ImGuiCond_FirstUseEver);

		EditorLayouts::Place("Outline Preferences");
		if (BeginPanel("Outline Preferences", &m_Open)) {
			DrawSelectionOutlineSection();

			Separator();

			DrawColliderAppearanceSection();
		}
		EndPanel();
	}

	// ========================================================================
	// SELECTION OUTLINE
	// ========================================================================

	void OutlinePreferencesPanel::DrawSelectionOutlineSection() {
		using namespace UI;

		if (BeginSection("Selection Outline", true)) {
			auto& outlineConfig = OutlineRenderer::Get().GetConfig();

			// Outline color
			Color outlineColor(m_Preferences.OutlineColor);
			if (PropertyColor4("Color", outlineColor, "Color of the selection outline")) {
				m_Preferences.OutlineColor = glm::vec4(outlineColor.r, outlineColor.g, outlineColor.b, outlineColor.a);
			}

			// Kernel size (outline thickness)
			int kernelSize = outlineConfig.KernelSize;
			BeginPropertyRow("Thickness", "Blur radius that controls outline width (1-10)");
			ImGui::SetNextItemWidth(-1);
			if (SliderInt("##OutlineKernelSize", kernelSize, 1, 10)) {
				outlineConfig.KernelSize = kernelSize;
			}
			EndPropertyRow();

			// Hardness
			float hardness = outlineConfig.OutlineHardness;
			if (PropertySlider("Hardness", hardness, 0.0f, 1.0f, "%.2f", "0 = soft glow, 1 = hard edge")) {
				outlineConfig.OutlineHardness = hardness;
			}

			// Inside alpha
			float insideAlpha = outlineConfig.InsideAlpha;
			if (PropertySlider("Inside Alpha", insideAlpha, 0.0f, 1.0f, "%.2f", "Opacity inside the outlined shape")) {
				outlineConfig.InsideAlpha = insideAlpha;
			}

			// Show behind objects
			bool showBehind = outlineConfig.ShowBehindObjects;
			if (PropertyCheckbox("Show Behind Objects", showBehind, "Outline visible through other geometry")) {
				outlineConfig.ShowBehindObjects = showBehind;
			}

			EndSection();
		}
	}

	// ========================================================================
	// COLLIDER APPEARANCE
	// ========================================================================

	void OutlinePreferencesPanel::DrawColliderAppearanceSection() {
		using namespace UI;

		if (BeginSection("Collider Appearance", true)) {

			// 2D Collider color
			Color color2D(m_Preferences.Collider2DColor);
			if (PropertyColor4("2D Color", color2D, "Color for Box2D / Circle2D collider outlines")) {
				m_Preferences.Collider2DColor = glm::vec4(color2D.r, color2D.g, color2D.b, color2D.a);
			}

			// 3D Collider color
			Color color3D(m_Preferences.Collider3DColor);
			if (PropertyColor4("3D Color", color3D, "Color for Bullet3D collider wireframes")) {
				m_Preferences.Collider3DColor = glm::vec4(color3D.r, color3D.g, color3D.b, color3D.a);
			}

			// Collider line width
			PropertySlider("Collider Line Width", m_Preferences.ColliderLineWidth, 1.0f, 10.0f, "%.1f", "Width of collider wireframe lines");

			// Gizmo line width (frustums, lights)
			PropertySlider("Gizmo Line Width", m_Preferences.GizmoLineWidth, 0.5f, 6.0f, "%.1f", "Width of frustum, light, and grid gizmo lines");

			EndSection();
		}
	}

} // namespace Lunex
