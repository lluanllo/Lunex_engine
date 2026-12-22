/**
 * @file GizmoSettingsPanel.h
 * @brief Gizmo Settings Panel - Pivot point and orientation controls
 * 
 * Features:
 * - Pivot Point selection (Median, Active, Individual, BoundingBox)
 * - Transform Orientation (Global, Local)
 * - Blender-style toolbar icons
 * - Floating panel on viewport left side
 */

#pragma once

#include "Renderer/Texture.h"
#include "Scene/Scene.h"
#include "../Viewport/SelectionTransform.h"

#include <glm/glm.hpp>
#include <functional>

namespace Lunex {

	// PivotPoint and TransformOrientation: Viewport/SelectionTransform.h

	// ============================================================================
	// GIZMO SETTINGS PANEL
	// ============================================================================

	class GizmoSettingsPanel {
	public:
		GizmoSettingsPanel() = default;
		~GizmoSettingsPanel() = default;

		// top: distance from the top of the viewport (lower when the mode selector has a second row)
		void OnImGuiRender(const glm::vec2& viewportBounds, 
						   const glm::vec2& viewportSize, 
						   bool toolbarEnabled, float top = 60.0f);

		// Getters
		PivotPoint GetPivotPoint() const { return m_PivotPoint; }
		TransformOrientation GetOrientation() const { return m_Orientation; }

		// Setters
		void SetPivotPoint(PivotPoint pivot) { m_PivotPoint = pivot; }
		void SetOrientation(TransformOrientation orientation) { m_Orientation = orientation; }

		// Pivot point and orientation images (missing files: drawn buttons)
		void LoadIcons();

	private:
		// Render helpers
		void RenderPivotPointButtons(float buttonSize, bool enabled);
		void RenderOrientationButtons(float buttonSize, bool enabled);

	private:
		// Settings
		PivotPoint m_PivotPoint = PivotPoint::MedianPoint;
		TransformOrientation m_Orientation = TransformOrientation::Global;

		// Pivot icons
		Ref<Texture2D> m_IconMedianPoint;
		Ref<Texture2D> m_IconActiveElement;
		Ref<Texture2D> m_IconIndividualOrigins;
		Ref<Texture2D> m_IconBoundingBox;

		// Orientation icons
		Ref<Texture2D> m_IconGlobal;
		Ref<Texture2D> m_IconLocal;
	};

} // namespace Lunex
