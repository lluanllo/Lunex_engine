/**
 * @file OutlinePreferencesPanel.h
 * @brief Outline & Collider Preferences Panel
 *
 * Opened from Preferences menu. Controls:
 * - Selection outline color, thickness, hardness, inside alpha
 * - 2D / 3D collider wireframe color and line width
 *
 * Saved with the project (Editor/Project/EditorSettings).
 */

#pragma once

#include "../UI/LunexUI.h"
#include "Editor/Preferences/OverlayPreferences.h"
#include <glm/glm.hpp>

namespace Lunex {

	class OutlinePreferencesPanel {
	public:
		OutlinePreferencesPanel() = default;
		~OutlinePreferencesPanel() = default;

		void OnImGuiRender();

		void Open()   { m_Open = true; }
		void Close()  { m_Open = false; }
		void Toggle() { m_Open = !m_Open; }
		bool IsOpen() const { return m_Open; }

		// Colors and line widths; the outline's shape is OutlineRenderer::Config
		OverlayPreferences& GetPreferences() { return m_Preferences; }
		const OverlayPreferences& GetPreferences() const { return m_Preferences; }

	private:
		void DrawSelectionOutlineSection();
		void DrawColliderAppearanceSection();

	private:
		bool m_Open = false;

		OverlayPreferences m_Preferences;
	};

} // namespace Lunex
