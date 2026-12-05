#pragma once

/**
 * @file EditorActions.h
 * @brief The named actions of the editor that keys are bound to (InputManager / Input
 * Settings): project and scene files, play, entity and content browser operations, gizmo
 * modes, Blender-style viewport keys (G / R / S, Shift+D, Alt+D, X, Shift+A) and debug toggles.
 */

#include "Viewport/TransformGizmo.h"

#include <functional>

namespace Lunex {

	class SceneSession;
	class ProjectController;
	class EntitySelection;
	class EntityOperations;
	class EditorCamera;
	class ContentBrowserPanel;
	class SceneHierarchyPanel;
	class ViewportPanel;
	class StatsPanel;
	class SettingsPanel;
	class ConsolePanel;
	class InputSettingsPanel;

	// What the actions act on
	struct EditorActionTargets {
		SceneSession& Scenes;
		ProjectController& Projects;
		EntitySelection& Selection;
		EntityOperations& Entities;
		EditorCamera& Camera;
		GizmoOperation& Gizmo;
		ContentBrowserPanel& ContentBrowser;
		SceneHierarchyPanel& Hierarchy;
		ViewportPanel& Viewport;
		StatsPanel& Stats;
		SettingsPanel& Settings;
		ConsolePanel& Console;
		InputSettingsPanel& InputSettings;
		std::function<void()> NewProject;   // the launcher's create page
	};

	namespace EditorActions {

		void Register(const EditorActionTargets& targets);

		// Mouse over the viewport in edit mode, nothing else owns the keyboard or the mouse
		bool CanUseViewportShortcut(const EditorActionTargets& targets);

	}

}
