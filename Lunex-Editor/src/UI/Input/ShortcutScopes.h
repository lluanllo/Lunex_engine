#pragma once

/**
 * @file ShortcutScopes.h
 * @brief The places of the editor that have their own shortcuts (see Input/InputScope.h).
 *
 * Who reports each one: Viewport (ViewportPanel, mouse over it or focused), Hierarchy and
 * Content Browser (their panels, focused), Node Editor (NodeGraphEditor, mouse over the canvas or
 * focused), the asset editors and the timeline (their windows, focused).
 */

#include "Input/InputScope.h"

#include <string>

namespace Lunex::ShortcutScope {

	inline const std::string Viewport = "Viewport";
	inline const std::string Hierarchy = "Scene Hierarchy";
	inline const std::string ContentBrowser = "Content Browser";
	inline const std::string NodeEditor = "Node Editor";
	inline const std::string MaterialEditor = "Material Editor";
	inline const std::string BlueprintEditor = "Blueprint Editor";
	inline const std::string GeometryNodesEditor = "Geometry Nodes Editor";
	inline const std::string AnimGraphEditor = "Animation Graph Editor";
	inline const std::string BehaviorEditor = "Behavior Tree Editor";
	inline const std::string NatureEditor = "Nature Editor";
	inline const std::string HairStudio = "Hair Studio";
	inline const std::string Simulation = "Simulation";
	inline const std::string DataTableEditor = "Data Table Editor";
	inline const std::string AudioEditor = "Audio Editor";
	inline const std::string SoundEditor = "Sound Graph Editor";
	inline const std::string AnimationEditor = "Animation Editor";
	inline const std::string Timeline = "Timeline";
	inline const std::string InterfaceEditor = "UI Editor";
	inline const std::string Sequencer = "Sequencer";

}
