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
			Add("BehaviorTree.Save", "Save the behavior tree", ShortcutScope::BehaviorEditor, { { Key::S, Ctrl } });
			Add("Hair.Save", "Save the hairstyle", ShortcutScope::HairStudio, { { Key::S, Ctrl } });
			Add("Hair.Undo", "Undo the last change of the hairstyle", ShortcutScope::HairStudio, { { Key::Z, Ctrl } });
			Add("Hair.Redo", "Redo the change of the hairstyle", ShortcutScope::HairStudio, { { Key::Y, Ctrl }, { Key::Z, Ctrl | Shift } });
			Add("Simulation.Save", "Save the simulation", ShortcutScope::Simulation, { { Key::S, Ctrl } });
			Add("Simulation.Play", "Play or pause the simulation", ShortcutScope::Simulation, { { Key::Space } });
			Add("Simulation.Restart", "Start the simulation again", ShortcutScope::Simulation, { { Key::R } });
			Add("Nature.Save", "Save the plant or the rock", ShortcutScope::NatureEditor, { { Key::S, Ctrl } });
			Add("Nature.Undo", "Undo the last change of the plant or rock", ShortcutScope::NatureEditor, { { Key::Z, Ctrl } });
			Add("Nature.Redo", "Redo the change of the plant or rock", ShortcutScope::NatureEditor, { { Key::Y, Ctrl }, { Key::Z, Ctrl | Shift } });
			Add("DataTable.Save", "Save the data table", ShortcutScope::DataTableEditor, { { Key::S, Ctrl } });
			Add("AudioEditor.Save", "Save the audio asset", ShortcutScope::AudioEditor, { { Key::S, Ctrl } });
			Add("SoundGraph.Save", "Save the sound graph", ShortcutScope::SoundEditor, { { Key::S, Ctrl } });
			Add("SoundGraph.Play", "Hear the sound graph, or stop it", ShortcutScope::SoundEditor, { { Key::Space } });
		}

		void RegisterSequencer() {
			const std::string& s = ShortcutScope::Sequencer;
			Add("Sequencer.Save", "Save the sequence", s, { { Key::S, Ctrl } });
			Add("Sequencer.TogglePlay", "Play / pause the sequence", s, { { Key::Space, None } });
			Add("Sequencer.PreviousFrame", "One frame back", s, { { Key::Left, None } });
			Add("Sequencer.NextFrame", "One frame forward", s, { { Key::Right, None } });
			Add("Sequencer.PreviousKey", "To the key before", s, { { Key::Down, None } });
			Add("Sequencer.NextKey", "To the next key", s, { { Key::Up, None } });
			Add("Sequencer.First", "To the start", s, { { Key::Left, Shift } });
			Add("Sequencer.Last", "To the end", s, { { Key::Right, Shift } });
			Add("Sequencer.InsertKey", "Key the active track (or the transform of the selected entity) here", s, { { Key::I, None } });
			Add("Sequencer.Delete", "Delete the selected keys and sections", s, { { Key::X, None }, { Key::Delete, None } });
			Add("Sequencer.Duplicate", "Duplicate the selected keys and sections", s, { { Key::D, Shift } });
			Add("Sequencer.Copy", "Copy the selected keys and sections", s, { { Key::C, Ctrl } });
			Add("Sequencer.Paste", "Paste at the playhead", s, { { Key::V, Ctrl } });
			Add("Sequencer.Split", "Split the selected sections at the playhead", s, { { Key::K, None } });
			Add("Sequencer.SelectAll", "Select everything", s, { { Key::A, None } });
			Add("Sequencer.DeselectAll", "Deselect everything", s, { { Key::A, Alt } });
			Add("Sequencer.Curves", "Keys / curves of the active track", s, { { Key::Tab, None } });
			Add("Sequencer.FrameAll", "Frame everything", s, { { Key::Home, None } });
		}

		void RegisterAnimation() {
			const std::string& t = ShortcutScope::Timeline;
			Add("Timeline.TogglePlay", "Play / pause", t, { { Key::Space, None } });
			Add("Timeline.PreviousFrame", "One frame back", t, { { Key::Left, None } });
			Add("Timeline.NextFrame", "One frame forward", t, { { Key::Right, None } });
			Add("Timeline.First", "Go to the start", t, { { Key::Left, Shift } });
			Add("Timeline.Last", "Go to the end", t, { { Key::Right, Shift } });

			const std::string& a = ShortcutScope::AnimationEditor;
			Add("AnimationEditor.InsertKey", "Insert keys on the shown channels at the current frame", a, { { Key::I, None } });
			Add("AnimationEditor.DeleteKey", "Delete the selected keys (NLA: strips)", a, { { Key::X, None }, { Key::Delete, None } });
			Add("AnimationEditor.TogglePlay", "Play / pause", a, { { Key::Space, None } });
			Add("AnimationEditor.PreviousFrame", "One frame back", a, { { Key::Left, None } });
			Add("AnimationEditor.NextFrame", "One frame forward", a, { { Key::Right, None } });
			Add("AnimationEditor.SelectAll", "Select every key (NLA: strip)", a, { { Key::A, None } });
			Add("AnimationEditor.DeselectAll", "Deselect everything", a, { { Key::A, Alt } });
			Add("AnimationEditor.InvertSelection", "Invert the selection", a, { { Key::I, Ctrl } });
			Add("AnimationEditor.Grab", "Move the selected keys with the mouse", a, { { Key::G, None } });
			Add("AnimationEditor.Scale", "Scale the selected keys with the mouse", a, { { Key::S, None } });
			Add("AnimationEditor.Duplicate", "Duplicate the selected keys (NLA: strips)", a, { { Key::D, Shift } });
			Add("AnimationEditor.Copy", "Copy the selected keys", a, { { Key::C, Ctrl } });
			Add("AnimationEditor.Paste", "Paste keys at the current frame", a, { { Key::V, Ctrl } });
			Add("AnimationEditor.Interpolation", "Interpolation of the selected keys", a, { { Key::T, None } });
			Add("AnimationEditor.Easing", "Easing of the selected keys", a, { { Key::E, Ctrl } });
			Add("AnimationEditor.HandleType", "Handle type of the selected keys", a, { { Key::V, None } });
			Add("AnimationEditor.KeyType", "Keyframe type of the selected keys", a, { { Key::R, None } });
			Add("AnimationEditor.Extrapolation", "Extrapolation of the curves", a, { { Key::E, Shift } });
			Add("AnimationEditor.FrameAll", "Frame everything", a, { { Key::Home, None } });
			Add("AnimationEditor.Sidebar", "Show / hide the sidebar", a, { { Key::N, None } });
			Add("AnimationEditor.AddStrip", "NLA: add a strip of a clip at the current frame", a, { { Key::A, Shift } });
			Add("AnimationEditor.Mute", "NLA: mute / unmute the selected strips", a, { { Key::H, None } });
			Add("AnimationEditor.Tweak", "NLA: edit the clip of the selected strip", a, { { Key::Tab, None } });
		}
	}

	void Register() {
		RegisterEdit();
		RegisterHierarchy();
		RegisterNodeEditor();
		RegisterAssetEditors();
		RegisterAnimation();
		RegisterSequencer();
	}

}
