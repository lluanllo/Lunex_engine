#include "stpch.h"
#include "Editor/Sculpt/SculptSession.h"
#include "EditorActions.h"
#include "Core/Input.h"

#include "Editor/Scene/SceneSession.h"
#include "Editor/Project/ProjectController.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Panels/ContentBrowser/ContentBrowserPanel.h"
#include "Panels/SceneHierarchyPanel.h"
#include "Panels/ViewportPanel.h"
#include "Panels/StatsPanel.h"
#include "Editor/Preferences/OverlayPreferences.h"
#include "Panels/ConsolePanel.h"
#include "Panels/InputSettingsPanel.h"
#include "Scene/Camera/EditorCamera.h"
#include "Input/ActionRegistry.h"
#include "Input/InputManager.h"
#include "UI/Input/ShortcutScopes.h"
#include "Editor/Input/PanelShortcuts.h"
#include "Editor/Viewport/SceneViews.h"
#include "Editor/Viewport/ViewportNavigation.h"

#include <imgui.h>

#include <utility>
#include <vector>

namespace Lunex::EditorActions {

	namespace {
		using Run = std::function<void()>;
		using Keys = std::vector<KeyChord>;
		constexpr uint8_t None = KeyModifiers::None, Ctrl = KeyModifiers::Ctrl, Shift = KeyModifiers::Shift, Alt = KeyModifiers::Alt;

		// Runs on key press while its scope is active
		void Add(const char* name, const char* description, const std::string& scope, Keys keys, Run run, bool remappable = true) {
			ActionInfo info{ name, description, scope, std::move(keys), remappable };
			InputManager::Get().Register(CreateRef<FunctionAction>(std::move(info), ActionContext::Pressed,
				[run](const ActionState&) { run(); }));
		}

		void Add(const char* name, const char* description, Keys keys, Run run, bool remappable = true) {
			Add(name, description, InputScope::Global, std::move(keys), std::move(run), remappable);
		}

		bool IsActive(const std::string& scope) { return InputManager::Get().IsScopeActive(scope); }

		// Keys that act on the selected entities: not from the settings or an asset editor, where the scene is out of mind
		bool InScene() { return IsActive(ShortcutScope::Viewport) || IsActive(ShortcutScope::Hierarchy); }

		// Delete acts on the place that has the focus
		void DeleteSelected(const EditorActionTargets& t) {
			if (!t.Scenes.IsEditing()) return;
			if (IsActive(ShortcutScope::ContentBrowser)) { t.ContentBrowser.DeleteSelectedItems(); return; }
			if (IsActive(ShortcutScope::Hierarchy)) { t.Entities.DeleteSelection(); return; }
			if (IsActive(ShortcutScope::InterfaceEditor)) { t.Entities.DeleteSelectionWithChildren(); return; }
			if (IsActive(ShortcutScope::Viewport) && !t.Selection.IsEmpty()) t.Entities.DeleteSelection();
		}

		void RegisterFileActions(const EditorActionTargets& t) {
			Add("Editor.NewProject", "Create new project", { { Key::N, Ctrl | Shift } }, [t] { if (t.NewProject) t.NewProject(); });
			Add("Editor.OpenProject", "Open project", { { Key::O, Ctrl | Shift } }, [t] { t.Projects.RequestOpenWithDialog(); });
			Add("Editor.SaveAll", "Save the scene, the open assets and the project", { { Key::S, Ctrl | Shift } }, [t] { if (t.SaveAll) t.SaveAll(); });
			Add("Editor.SaveProject", "Save project", {}, [t] { t.Projects.Save(); });
			Add("Editor.SaveScene", "Save current scene", { { Key::S, Ctrl } }, [t] { t.Scenes.Save(); });
			Add("Editor.SaveSceneAs", "Save the scene to another file", { { Key::S, Ctrl | Alt } }, [t] { t.Scenes.SaveAs(); });
			Add("Editor.OpenScene", "Open scene", { { Key::O, Ctrl } }, [t] { t.Scenes.RequestOpenWithDialog(); });
			Add("Editor.NewScene", "Create new scene", { { Key::N, Ctrl } }, [t] { t.Scenes.RequestNew(); });
			Add("Editor.PlayScene", "Play/Stop scene", { { Key::P, Ctrl } }, [t] { t.Scenes.TogglePlay(); });
			Add("Editor.PauseScene", "Pause/Resume Play or Simulate", { { Key::P, Ctrl | Shift } }, [t] { t.Scenes.TogglePause(); });
			Add("Editor.StepFrame", "Advance the paused scene one frame", { { Key::F10 } }, [t] { t.Scenes.StepFrame(); });
			Add("Editor.CompileProject", "Compile the project into a game", { { Key::B, Ctrl | Shift } }, [t] { if (t.CompileProject) t.CompileProject(); });
			Add("Editor.Search", "Search commands, entities and files", { { Key::Space, Ctrl } }, [t] { if (t.Search) t.Search(); });
		}

		void RegisterSelectionActions(const EditorActionTargets& t) {
			Add("Editor.DuplicateEntity", "Duplicate the selected entities", { { Key::D, Ctrl } },
				[t] { if (t.Scenes.IsEditing() && InScene()) t.Entities.DuplicateSelection(); });
			Add("Editor.SelectAll", "Select every entity (viewport or hierarchy)", { { Key::A, Ctrl } }, [t] {
				if (t.Scenes.IsEditing() && InScene()) t.Entities.SelectAll();
			});
			// Entities: viewport or hierarchy. The Content Browser's own keys (files) replace these there
			auto clipboard = [t](const char* name, const char* description, KeyCode key, std::function<void()> run) {
				Add(name, description, { { key, Ctrl } }, [t, run] {
					if (t.Scenes.IsEditing() && SculptSession::Get().GetMode() == InteractionMode::Object &&
						!ImGui::GetIO().WantTextInput && InScene()) run();
				});
			};
			clipboard("Editor.CopyEntities", "Copy the selected entities", Key::C, [t] { t.Entities.CopyToClipboard(); });
			clipboard("Editor.CutEntities", "Cut the selected entities", Key::X, [t] { t.Entities.CutToClipboard(); });
			clipboard("Editor.PasteEntities", "Paste entities", Key::V, [t] { t.Entities.Paste(); });
			Add("Editor.DeleteSelected", "Delete the selection of the focused panel", { { Key::Delete } }, [t] { DeleteSelected(t); });
			Add("Editor.RenameSelected", "Rename the selected entity", { { Key::F2 } }, [t] { if (InScene()) t.Hierarchy.RenameSelectedEntity(); });
			Add("Editor.ClearSelection", "Clear selection in all panels", { { Key::Escape } }, [t] {
				if (!InScene() && !IsActive(ShortcutScope::ContentBrowser)) return;
				t.Selection.Clear();
				t.ContentBrowser.ClearSelection();
			});
		}

		// Blender's H, Shift+H and Alt+H, from the viewport or the hierarchy. Not while playing
		void RegisterVisibilityActions(const EditorActionTargets& t) {
			auto visibility = [t](const char* name, const char* description, Keys keys, Run run) {
				Add(name, description, std::move(keys), [t, run] {
					if (t.Scenes.IsEditing() && InScene() && SculptSession::Get().GetMode() == InteractionMode::Object &&
						!ImGui::GetIO().WantTextInput && !t.Viewport.IsTransforming() && !t.Camera.IsFlyCameraActive()) run();
				});
			};
			visibility("Editor.HideSelected", "Hide the selected entities while editing", { { Key::H } }, [t] {
				t.Entities.HideSelection();
				// (in the viewport what is not seen should not be moved or deleted by the next key)
				if (IsActive(ShortcutScope::Viewport)) t.Selection.Clear();
			});
			visibility("Editor.IsolateSelected", "Hide everything but the selected entities while editing", { { Key::H, Shift } }, [t] {
				const auto& selected = t.Selection.GetAll();
				t.Entities.Isolate({ selected.begin(), selected.end() });
			});
			visibility("Editor.ShowAll", "Show everything hidden while editing", { { Key::H, Alt } }, [t] { t.Entities.ShowAll(); });
		}

		void RegisterContentBrowserActions(const EditorActionTargets& t) {
			const std::string& s = ShortcutScope::ContentBrowser;
			Add("Editor.SelectAllFiles", "Select everything in the folder", s, { { Key::A, Ctrl } }, [t] { t.ContentBrowser.SelectAll(); });
			Add("Editor.Copy", "Copy the selected files", s, { { Key::C, Ctrl } }, [t] { t.ContentBrowser.CopySelectedItems(); });
			Add("Editor.Cut", "Cut the selected files", s, { { Key::X, Ctrl } }, [t] { t.ContentBrowser.CutSelectedItems(); });
			Add("Editor.Paste", "Paste files", s, { { Key::V, Ctrl } }, [t] { t.ContentBrowser.PasteItems(); });
			Add("Editor.DuplicateFile", "Duplicate the selected file", s, { { Key::D, Ctrl } }, [t] { t.ContentBrowser.DuplicateSelectedItem(); });
			Add("Editor.RenameFile", "Rename the selected file", s, { { Key::F2 } }, [t] { t.ContentBrowser.RenameSelectedItem(); });
			Add("Editor.NavigateBack", "Back to the previous folder", s, { { Key::Left, Alt } }, [t] { t.ContentBrowser.NavigateBack(); });
			Add("Editor.NavigateForward", "Forward to the next folder", s, { { Key::Right, Alt } }, [t] { t.ContentBrowser.NavigateForward(); });
			Add("Editor.NavigateUp", "Go to the parent folder", s, { { Key::Up, Alt } }, [t] { t.ContentBrowser.NavigateUp(); });
		}

		void RegisterGizmoActions(const EditorActionTargets& t) {
			auto set = [t](GizmoOperation operation) { return [t, operation] { if (!t.Viewport.IsTransforming()) t.Gizmo = operation; }; };
			Add("Gizmo.None", "Hide the gizmo", { { Key::D1 } }, set(GizmoOperation::None), false);
			Add("Gizmo.Translate", "Translate gizmo", { { Key::D2 } }, set(GizmoOperation::Translate), false);
			Add("Gizmo.Rotate", "Rotate gizmo", { { Key::D3 } }, set(GizmoOperation::Rotate), false);
			Add("Gizmo.Scale", "Scale gizmo", { { Key::D4 } }, set(GizmoOperation::Scale), false);
		}

		void RegisterViewportActions(const EditorActionTargets& t) {
			auto viewport = [t](const char* name, const char* description, Keys keys, Run run) {
				// Entity tools: Object mode only (Sculpt and Pose mode give these keys to their own tools)
				Add(name, description, ShortcutScope::Viewport, std::move(keys), [t, run] {
					if (CanUseViewportShortcut(t) && SculptSession::Get().GetMode() == InteractionMode::Object) run();
				});
			};
			using Mode = ModalTransform::Mode;
			// (also while simulating: the bodies go with the hand)
			auto transform = [t](const char* name, const char* description, KeyCode key, Mode mode) {
				Add(name, description, ShortcutScope::Viewport, { { key } }, [t, mode] {
					if ((CanUseViewportShortcut(t) || (t.Scenes.Mode() == SceneMode::Simulate && !t.Camera.IsFlyCameraActive() && !ImGui::GetIO().WantTextInput)) &&
						!t.Viewport.IsHoldingBody() && SculptSession::Get().GetMode() == InteractionMode::Object) t.Viewport.BeginModalTransform(mode);
				});
			};
			transform("Viewport.Move", "Move the selection with the mouse (X / Y / Z lock an axis, type an amount)", Key::G, Mode::Move);
			transform("Viewport.Rotate", "Rotate the selection with the mouse", Key::R, Mode::Rotate);
			transform("Viewport.Scale", "Scale the selection with the mouse", Key::S, Mode::Scale);
			viewport("Viewport.Duplicate", "Duplicate the selection and move the copies", { { Key::D, Shift } },
				[t] { if (!t.Entities.DuplicateSelection().empty()) t.Viewport.BeginModalTransform(Mode::Move); });
			viewport("Viewport.Instance", "Instance the selection (shared materials) and move the copies", { { Key::D, Alt } },
				[t] { if (!t.Entities.InstanceSelection().empty()) t.Viewport.BeginModalTransform(Mode::Move); });
			viewport("Viewport.Delete", "Delete the selection", { { Key::X } }, [t] { t.Entities.DeleteSelection(); });
			viewport("Viewport.AddMenu", "Add an entity where the mouse points", { { Key::A, Shift } }, [t] { t.Viewport.OpenAddMenu(); });
		}

		// Blender numpad views; they also work while the game runs
		void RegisterViewActions(const EditorActionTargets& t) {
			auto view = [t](const char* name, const char* description, Keys keys, std::function<void(Scene&)> run) {
				Add(name, description, ShortcutScope::Viewport, std::move(keys), [t, run] {
					if (t.Scenes.Active() && !t.Scenes.IsPlaying() && !t.Viewport.IsTransforming()) run(*t.Scenes.Active());
				});
			};
			using Axis = EditorCamera::ViewAxis;
			auto snap = [t](Axis axis) { return [t, axis](Scene&) { t.Camera.SnapToAxis(axis); }; };
			auto orbit = [t](int right, int down) { return [t, right, down](Scene&) { ViewportNavigation::OrbitStep(t.Camera, right, down); }; };
			view("View.Front", "Look from the front", { { Key::KP1 } }, snap(Axis::Front));
			view("View.Back", "Look from the back", { { Key::KP1, Ctrl } }, snap(Axis::Back));
			view("View.Right", "Look from the right", { { Key::KP3 } }, snap(Axis::Right));
			view("View.Left", "Look from the left", { { Key::KP3, Ctrl } }, snap(Axis::Left));
			view("View.Top", "Look from above", { { Key::KP7 } }, snap(Axis::Top));
			view("View.Bottom", "Look from below", { { Key::KP7, Ctrl } }, snap(Axis::Bottom));
			view("View.Opposite", "Look from the opposite side", { { Key::KP9 } }, [t](Scene&) { t.Camera.ViewOpposite(); });
			view("View.ToggleOrthographic", "Switch perspective / orthographic", { { Key::KP5 } }, [t](Scene&) { t.Camera.ToggleOrthographic(); });
			view("View.OrbitLeft", "Orbit 15 degrees left", { { Key::KP4 } }, orbit(-1, 0));
			view("View.OrbitRight", "Orbit 15 degrees right", { { Key::KP6 } }, orbit(1, 0));
			view("View.OrbitUp", "Orbit 15 degrees up", { { Key::KP8 } }, orbit(0, -1));
			view("View.OrbitDown", "Orbit 15 degrees down", { { Key::KP2 } }, orbit(0, 1));
			// Saved views (Editor/Viewport/SceneViews)
			for (size_t i = 0; i < 9; i++) {
				const std::string n = std::to_string(i + 1);
				const KeyCode key = static_cast<KeyCode>(static_cast<uint16_t>(Key::D1) + i);
				view(("View.GoTo" + n).c_str(), ("Go to the saved view " + n).c_str(), { { key, Shift } }, [t, i](Scene&) { t.Views.Go(i, t.Camera); });
				view(("View.Save" + n).c_str(), ("Save this view as number " + n).c_str(), { { key, Ctrl } }, [t, i](Scene&) { t.Views.Save(i, t.Camera); });
			}
			view("View.FrameSelected", "Frame the selected entity", { { Key::F }, { Key::KPDecimal } },
				[t](Scene& scene) {
					// (in Hair Comb mode F and the mouse size the brush)
					if (SculptSession::Get().IsHairCombing() && Input::IsKeyPressed(Key::F)) return;
					ViewportNavigation::Frame(t.Camera, scene, t.Selection.GetActive());
				});
			view("View.Camera", "Look through the selected camera (else the scene's primary camera)", { { Key::KP0 } },
				[t](Scene& scene) { ViewportNavigation::LookThroughCamera(t.Camera, scene, t.Selection.GetActive()); });
			view("View.CameraToView", "Move the selected camera (else the primary one) to the view", { { Key::KP0, Ctrl | Alt } },
				[t](Scene& scene) { if (t.Scenes.IsEditing()) ViewportNavigation::CameraToView(t.Camera, scene, t.Selection.GetActive()); });
			view("View.LockCameraToView", "Look through the camera and move it by navigating the view", {},
				[t](Scene&) { t.Viewport.GetSettings().LockCameraToView = !t.Viewport.GetSettings().LockCameraToView; });
			view("View.ToggleOverlays", "Show / hide the overlays (grid, outlines, icons, frustums)", { { Key::Z, Shift | Alt } },
				[t](Scene&) { t.Viewport.GetSettings().ShowOverlays = !t.Viewport.GetSettings().ShowOverlays; });
			view("View.HearScene", "Hear the sounds of the scene from the view, without playing it", {},
				[t](Scene&) { t.Viewport.GetSettings().HearScene = !t.Viewport.GetSettings().HearScene; });
			view("View.ToggleGizmos", "Show / hide the transform and navigation gizmos", {},
				[t](Scene&) { t.Viewport.GetSettings().ShowGizmos = !t.Viewport.GetSettings().ShowGizmos; });
		}

		void RegisterDebugActions(const EditorActionTargets& t) {
			Add("Debug.ToggleStats", "Toggle stats panel", { { Key::F1 } }, [t] { t.Stats.Toggle(); });
			Add("Debug.ToggleColliders", "Toggle collider visualization", { { Key::F3 } }, [t] {
				const bool show = !t.Overlays.ShowColliders2D;
				t.Overlays.ShowColliders2D = show;
				t.Overlays.ShowColliders3D = show;
			});
			Add("Debug.ToggleNavigation", "Toggle navigation mesh visualization", { { Key::F4 } }, [t] { t.Overlays.ShowNavigation = !t.Overlays.ShowNavigation; });
			Add("Debug.ToggleConsole", "Toggle console panel", { { Key::GraveAccent } }, [t] { t.Console.Toggle(); });
			Add("Preferences.InputSettings", "Open input settings", { { Key::K, Ctrl } }, [t] { t.InputSettings.Open(); });
		}
	}

	bool CanUseViewportShortcut(const EditorActionTargets& t) {
		return t.Scenes.IsEditing() && t.Scenes.Active() && t.Viewport.IsViewportHovered() &&
			!ImGui::GetIO().WantTextInput && !t.Camera.IsFlyCameraActive() && !t.Viewport.IsTransforming();
	}

	void Register(const EditorActionTargets& t) {
		RegisterFileActions(t);
		RegisterSelectionActions(t);
		RegisterVisibilityActions(t);
		RegisterContentBrowserActions(t);
		RegisterGizmoActions(t);
		RegisterViewportActions(t);
		RegisterViewActions(t);
		RegisterDebugActions(t);
		PanelShortcuts::Register();
		LNX_LOG_INFO("Registered {0} editor actions", ActionRegistry::Get().GetActionCount());
	}

}
