#include "stpch.h"
#include "PanelShortcuts.h"

#include "UI/Input/ShortcutScopes.h"
#include "Input/InputManager.h"

#include <utility>
#include <vector>

namespace Lunex::PanelShortcuts {

	namespace {
		using Keys = std::vector<KeyChord>;
		constexpr uint8_t None = KeyModifiers::None, Ctrl = KeyModifiers::Ctrl, Shift = KeyModifiers::Shift, Alt = KeyModifiers::Alt;

		void Add(const char* name, const char* description, const std::string& scope, Keys keys) {
			InputManager::Get().Register(CreateRef<PolledAction>(ActionInfo{ name, description, scope, std::move(keys) }));
		}

		void RegisterEdit() {
			Add("Edit.Undo", "Undo the last change of the scene", InputScope::Global, { { Key::Z, Ctrl } });
			Add("Edit.Redo", "Redo the change undone last", InputScope::Global, { { Key::Y, Ctrl }, { Key::Z, Ctrl | Shift } });
		}

		void RegisterHierarchy() {
			const std::string& s = ShortcutScope::Hierarchy;
			Add("Hierarchy.Group", "Put the selection in a new group", s, { { Key::G, Ctrl } });
			Add("Hierarchy.Ungroup", "Dissolve the selected group", s, { { Key::G, Alt } });
		}

		void RegisterNodeEditor() {
			const std::string& s = ShortcutScope::NodeEditor;
			Add("NodeEditor.AddMenu", "Add a node where the mouse points", s, { { Key::A, Shift } });
			Add("NodeEditor.Grab", "Move the selected nodes with the mouse", s, { { Key::G, None } });
			Add("NodeEditor.Delete", "Delete the selected nodes", s, { { Key::X, None } });
			Add("NodeEditor.Duplicate", "Duplicate the selected nodes", s, { { Key::D, Shift } });
			Add("NodeEditor.Copy", "Copy the selected nodes (system clipboard: also between materials)", s, { { Key::C, Ctrl } });
			Add("NodeEditor.Paste", "Paste nodes where the mouse points", s, { { Key::V, Ctrl } });
			Add("NodeEditor.Link", "Link the selected nodes (Node Wrangler)", s, { { Key::F, None } });
			Add("NodeEditor.LinkReplace", "Link the selected nodes, replacing existing links", s, { { Key::F, Shift } });
			Add("NodeEditor.Dissolve", "Delete the selected nodes and keep the flow connected", s, { { Key::X, Ctrl } });
			Add("NodeEditor.SwapInputs", "Swap the links of the first two connected inputs", s, { { Key::S, Alt } });
			Add("NodeEditor.HideUnused", "Hide / show the unused sockets", s, { { Key::H, Ctrl } });
			Add("NodeEditor.TextureSetup", "Add a texture setup to the selected node", s, { { Key::T, Ctrl } });
			Add("NodeEditor.PrincipledSetup", "Add the texture setup of a principled material", s, { { Key::T, Ctrl | Shift } });
			Add("NodeEditor.Group", "Make a group of the selected nodes and enter it", s, { { Key::G, Ctrl } });
			Add("NodeEditor.Ungroup", "Dissolve the selected groups", s, { { Key::G, Ctrl | Alt } });
			Add("NodeEditor.EnterGroup", "Enter the selected group (leave it when none)", s, { { Key::Tab, None } });
			Add("NodeEditor.ExitGroup", "Leave the group", s, { { Key::Tab, Ctrl } });
			Add("NodeEditor.FrameAll", "Frame every node", s, { { Key::Home, None } });
			Add("NodeEditor.FrameSelected", "Frame the selected nodes", s, { { Key::Period, None }, { Key::KPDecimal, None } });
		}

		void RegisterAssetEditors() {
			Add("MaterialEditor.Save", "Save the material", ShortcutScope::MaterialEditor, { { Key::S, Ctrl } });
			Add("BlueprintEditor.Save", "Save the blueprint", ShortcutScope::BlueprintEditor, { { Key::S, Ctrl } });
			Add("GeometryNodes.Save", "Save the geometry nodes", ShortcutScope::GeometryNodesEditor, { { Key::S, Ctrl } });
			Add("AnimGraph.Save", "Save the animation graph", ShortcutScope::AnimGraphEditor, { { Key::S, Ctrl } });
			Add("AudioEditor.Save", "Save the audio asset", ShortcutScope::AudioEditor, { { Key::S, Ctrl } });
		}

		void RegisterAnimation() {
			const std::string& t = ShortcutScope::Timeline;
			Add("Timeline.TogglePlay", "Play / pause", t, { { Key::Space, None } });
			Add("Timeline.PreviousFrame", "One frame back", t, { { Key::Left, None } });
			Add("Timeline.NextFrame", "One frame forward", t, { { Key::Right, None } });
			Add("Timeline.First", "Go to the start", t, { { Key::Left, Shift } });
			Add("Timeline.Last", "Go to the end", t, { { Key::Right, Shift } });

			const std::string& a = ShortcutScope::AnimationEditor;
			Add("AnimationEditor.InsertKey", "Key the selected bone (position and rotation)", a, { { Key::I, None } });
			Add("AnimationEditor.DeleteKey", "Delete the selected key", a, { { Key::Delete, None } });
			Add("AnimationEditor.TogglePlay", "Play / pause", a, { { Key::Space, None } });
		}
	}

	void Register() {
		RegisterEdit();
		RegisterHierarchy();
		RegisterNodeEditor();
		RegisterAssetEditors();
		RegisterAnimation();
	}

}
