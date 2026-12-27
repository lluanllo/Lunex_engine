#pragma once

/**
 * @file EditorActions.h
 * @brief The named actions of the editor that key events run (InputManager / Input Settings),
 * each with its scope and default keys: project and scene files, play, entity and content
 * browser operations, gizmo modes, Blender-style viewport keys (G / R / S, Shift+D, Alt+D, X,
 * Shift+A), the numpad views, overlays, camera to view and debug toggles. Register also adds the panels' own shortcuts
 * (Editor/Input/PanelShortcuts).
 */

#include "Viewport/TransformGizmo.h"

#include <functional>

namespace Lunex {

	class SceneSession;
	class ProjectController;
	class EntitySelection;
	class EntityOperations;
	class EditorCamera;
	class SceneViews;
	class ContentBrowserPanel;
	class SceneHierarchyPanel;
	class ViewportPanel;
	class StatsPanel;
	struct OverlayPreferences;
	class ConsolePanel;
	class InputSettingsPanel;

	// What the actions act on
	struct EditorActionTargets {
		SceneSession& Scenes;
		ProjectController& Projects;
		EntitySelection& Selection;
		EntityOperations& Entities;
		EditorCamera& Camera;
		SceneViews& Views;
		GizmoOperation& Gizmo;
		ContentBrowserPanel& ContentBrowser;
		SceneHierarchyPanel& Hierarchy;
		ViewportPanel& Viewport;
		StatsPanel& Stats;
		OverlayPreferences& Overlays;
		ConsolePanel& Console;
		InputSettingsPanel& InputSettings;
		std::function<void()> NewProject;   // the launcher's create page
		std::function<void()> CompileProject;   // Build > Compile Project
		std::function<void()> Search;           // the box that finds everything
		std::function<void()> SaveAll;
	};

	namespace EditorActions {

		void Register(const EditorActionTargets& targets);

		// Mouse over the viewport in edit mode, nothing else owns the keyboard or the mouse
		bool CanUseViewportShortcut(const EditorActionTargets& targets);

	}

}
