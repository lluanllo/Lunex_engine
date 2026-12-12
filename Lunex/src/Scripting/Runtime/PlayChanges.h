#pragma once

/**
 * @file PlayChanges.h
 * @brief What a running game changed outside its scene (GameWorld, GameSettings).
 *
 * Undo puts it back. The script system and the blueprint system each call it once their own
 * "game stopped" events have run, so changes made by those last events are undone too. Calling
 * it again does nothing.
 */

namespace Lunex::PlayChanges {

	void Undo();

}
