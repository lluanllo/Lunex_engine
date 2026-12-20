#pragma once

/**
 * @file SequenceScreen.h
 * @brief What sequences show over the picture of the game: black bars, the fade and the subtitles.
 */

#include "Cinematics/SequenceProperties.h"

#include <glm/glm.hpp>

struct ImDrawList;

namespace Lunex::Cinematics {

	// What every sequence that plays puts there (SequenceSystem, or the Sequencer of the editor)
	ScreenState& Screen();

	// Draws Screen() over a picture of the game (pixels of the window)
	void DrawScreen(ImDrawList* drawList, const glm::vec2& min, const glm::vec2& size);

}
