#pragma once

/**
 * @file EditorSettings.h
 * @brief The editor's options saved with the project: overlays, grid, gizmo pivot and axes,
 * content browser view, frames per second.
 *
 * Each one is a settings section (Project/Settings/ProjectSettings.h) next to the engine's
 * (render, post processing, physics: Project/Settings/EngineSettings.h).
 */

namespace Lunex {

	struct OverlayPreferences;
	struct ContentBrowserPreferences;
	struct FramePacingPreferences;
	class GizmoSettingsPanel;

	struct EditorSettingsTargets {
		OverlayPreferences& Overlays;
		GizmoSettingsPanel& Gizmos;      // pivot point, orientation
		ContentBrowserPreferences& ContentBrowser;
		FramePacingPreferences& Pacing;
	};

	namespace EditorSettings {
		// Once: the targets must outlive the editor's use of the project file
		void RegisterSections(const EditorSettingsTargets& targets);
	}

}
