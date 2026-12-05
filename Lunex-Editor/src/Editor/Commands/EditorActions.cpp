#include "stpch.h"
#include "EditorActions.h"

#include "Editor/Scene/SceneSession.h"
#include "Editor/Project/ProjectController.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Panels/ContentBrowser/ContentBrowserPanel.h"
#include "Panels/SceneHierarchyPanel.h"
#include "Panels/ViewportPanel.h"
#include "Panels/StatsPanel.h"
#include "Panels/SettingsPanel.h"
#include "Panels/ConsolePanel.h"
#include "Panels/InputSettingsPanel.h"
#include "Scene/Camera/EditorCamera.h"
#include "Input/ActionRegistry.h"
#include "Input/InputManager.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <cstring>

namespace Lunex::EditorActions {

	namespace {
		using Run = std::function<void()>;

		// "Editor.X" style action run on key press
		void Add(const char* name, const char* description, Run run, bool remappable = true) {
			ActionRegistry::Get().Register(name, CreateRef<FunctionAction>(name, ActionContext::Pressed,
				[run](const ActionState&) { run(); }, description, remappable));
		}

		// Delete acts on the panel that has the focus, else on whichever has a selection
		void DeleteSelected(const EditorActionTargets& t) {
			if (!t.Scenes.IsEditing()) return;
			const ImGuiWindow* window = ImGui::GetCurrentContext()->NavWindow;
			const char* focused = window ? window->Name : "";
			if (std::strcmp(focused, "Content Browser") == 0) { t.ContentBrowser.DeleteSelectedItems(); return; }
			if (std::strcmp(focused, "Scene Hierarchy") == 0) { t.Entities.DeleteSelection(); return; }
			if (t.ContentBrowser.HasSelection()) { t.ContentBrowser.DeleteSelectedItems(); return; }
			if (!t.Selection.IsEmpty()) { t.Entities.DeleteSelection(); return; }
			LNX_LOG_WARN("Delete pressed but no items selected in any panel");
		}

		void RegisterFileActions(const EditorActionTargets& t) {
			Add("Editor.NewProject", "Create new project", [t] { if (t.NewProject) t.NewProject(); });
			Add("Editor.OpenProject", "Open project", [t] { t.Projects.OpenWithDialog(); });
			Add("Editor.SaveProject", "Save project", [t] { t.Projects.Save(); });
			Add("Editor.SaveScene", "Save current scene", [t] { t.Scenes.Save(); });
			Add("Editor.OpenScene", "Open scene", [t] { t.Scenes.OpenWithDialog(); });
			Add("Editor.NewScene", "Create new scene", [t] { t.Scenes.New(); });
			Add("Editor.PlayScene", "Play/Stop scene", [t] { t.Scenes.TogglePlay(); });
		}

		void RegisterSelectionActions(const EditorActionTargets& t) {
			Add("Editor.DuplicateEntity", "Duplicate selected entity/item", [t] { if (t.Scenes.IsEditing()) t.Entities.DuplicateSelection(); });
			Add("Editor.SelectAll", "Select all items in focused panel", [t] {
				if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) t.Entities.SelectAll();
			});
			Add("Editor.DeleteSelected", "Delete selected items (context-aware)", [t] { DeleteSelected(t); });
			Add("Editor.RenameSelected", "Rename selected item", [t] { t.Hierarchy.RenameSelectedEntity(); });
			Add("Editor.ClearSelection", "Clear selection in all panels", [t] {
				t.Selection.Clear();
				t.ContentBrowser.ClearSelection();
			});
		}

		void RegisterContentBrowserActions(const EditorActionTargets& t) {
			Add("Editor.Copy", "Copy selected items", [t] { t.ContentBrowser.CopySelectedItems(); });
			Add("Editor.Cut", "Cut selected items", [t] { t.ContentBrowser.CutSelectedItems(); });
			Add("Editor.Paste", "Paste items", [t] { t.ContentBrowser.PasteItems(); });
			Add("Editor.NavigateBack", "Navigate back in Content Browser", [t] { t.ContentBrowser.NavigateBack(); });
			Add("Editor.NavigateForward", "Navigate forward in Content Browser", [t] { t.ContentBrowser.NavigateForward(); });
			Add("Editor.NavigateUp", "Navigate to parent directory", [t] { t.ContentBrowser.NavigateUp(); });
		}

		void RegisterGizmoActions(const EditorActionTargets& t) {
			auto set = [t](GizmoOperation operation) { return [t, operation] { if (!t.Viewport.IsTransforming()) t.Gizmo = operation; }; };
			Add("Gizmo.None", "Deselect gizmo", set(GizmoOperation::None), false);
			Add("Gizmo.Translate", "Translate gizmo", set(GizmoOperation::Translate), false);
			Add("Gizmo.Rotate", "Rotate gizmo", set(GizmoOperation::Rotate), false);
			Add("Gizmo.Scale", "Scale gizmo", set(GizmoOperation::Scale), false);
		}

		void RegisterViewportActions(const EditorActionTargets& t) {
			auto viewport = [t](const char* name, const char* description, Run run) {
				Add(name, description, [t, run] { if (CanUseViewportShortcut(t)) run(); });
			};
			using Mode = ModalTransform::Mode;
			viewport("Viewport.Move", "Move the selection with the mouse (X / Y / Z lock an axis, type an amount)",
				[t] { t.Viewport.BeginModalTransform(Mode::Move); });
			viewport("Viewport.Rotate", "Rotate the selection with the mouse", [t] { t.Viewport.BeginModalTransform(Mode::Rotate); });
			viewport("Viewport.Scale", "Scale the selection with the mouse", [t] { t.Viewport.BeginModalTransform(Mode::Scale); });
			viewport("Viewport.Duplicate", "Duplicate the selection and move the copies",
				[t] { if (!t.Entities.DuplicateSelection().empty()) t.Viewport.BeginModalTransform(Mode::Move); });
			viewport("Viewport.Instance", "Instance the selection (shared materials) and move the copies",
				[t] { if (!t.Entities.InstanceSelection().empty()) t.Viewport.BeginModalTransform(Mode::Move); });
			viewport("Viewport.Delete", "Delete the selection", [t] { t.Entities.DeleteSelection(); });
			viewport("Viewport.AddMenu", "Add an entity where the mouse points", [t] { t.Viewport.OpenAddMenu(); });

			// Configs saved before these actions existed get their keys
			auto& input = InputManager::Get();
			input.BindDefault(Key::G, KeyModifiers::None, "Viewport.Move");
			input.BindDefault(Key::R, KeyModifiers::None, "Viewport.Rotate");
			input.BindDefault(Key::S, KeyModifiers::None, "Viewport.Scale");
			input.BindDefault(Key::D, KeyModifiers::Shift, "Viewport.Duplicate");
			input.BindDefault(Key::D, KeyModifiers::Alt, "Viewport.Instance");
			input.BindDefault(Key::X, KeyModifiers::None, "Viewport.Delete");
			input.BindDefault(Key::A, KeyModifiers::Shift, "Viewport.AddMenu");
		}

		void RegisterDebugActions(const EditorActionTargets& t) {
			Add("Debug.ToggleStats", "Toggle stats panel", [t] { t.Stats.Toggle(); });
			Add("Debug.ToggleColliders", "Toggle collider visualization", [t] {
				const bool show = !t.Settings.GetShowPhysicsColliders();
				t.Settings.SetShowPhysicsColliders(show);
				t.Settings.SetShowPhysics3DColliders(show);
			});
			Add("Debug.ToggleConsole", "Toggle console panel", [t] { t.Console.Toggle(); });
			Add("Preferences.InputSettings", "Open input settings", [t] { t.InputSettings.Open(); });
		}
	}

	bool CanUseViewportShortcut(const EditorActionTargets& t) {
		return t.Scenes.IsEditing() && t.Scenes.Active() && t.Viewport.IsViewportHovered() &&
			!ImGui::GetIO().WantTextInput && !t.Camera.IsFlyCameraActive() && !t.Viewport.IsTransforming();
	}

	void Register(const EditorActionTargets& t) {
		RegisterFileActions(t);
		RegisterSelectionActions(t);
		RegisterContentBrowserActions(t);
		RegisterGizmoActions(t);
		RegisterViewportActions(t);
		RegisterDebugActions(t);
		LNX_LOG_INFO("Registered {0} editor actions", ActionRegistry::Get().GetActionCount());
	}

}
