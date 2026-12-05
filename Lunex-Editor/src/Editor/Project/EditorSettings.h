#pragma once

/**
 * @file EditorSettings.h
 * @brief The editor's options saved with the project: overlays, grid, gizmo pivot and axes,
 * content browser view.
 *
 * Each one is a settings section (Project/Settings/ProjectSettings.h) next to the engine's
 * (render, post processing, physics: Project/Settings/EngineSettings.h).
 */

namespace Lunex {

	struct OverlayPreferences;
	struct ContentBrowserPreferences;
	class SettingsPanel;
	class GizmoSettingsPanel;

	struct EditorSettingsTargets {
		OverlayPreferences& Overlays;
		SettingsPanel& Settings;         // collider overlays
		GizmoSettingsPanel& Gizmos;      // pivot point, orientation
		ContentBrowserPreferences& ContentBrowser;
	};

	namespace EditorSettings {
		// Once: the targets must outlive the editor's use of the project file
		void RegisterSections(const EditorSettingsTargets& targets);
	}

}
