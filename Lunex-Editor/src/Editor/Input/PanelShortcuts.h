#pragma once

/**
 * @file PanelShortcuts.h
 * @brief The keys the panels read themselves (Shortcuts::Pressed), registered as remappable
 * polled actions with their scope and default keys: undo / redo, hierarchy groups, node editor
 * (Blender and Node Wrangler keys), asset editors, timeline and animation editor.
 *
 * The editor's command actions, run by key events, live in Editor/Commands/EditorActions.
 */

namespace Lunex::PanelShortcuts {

	void Register();

}
