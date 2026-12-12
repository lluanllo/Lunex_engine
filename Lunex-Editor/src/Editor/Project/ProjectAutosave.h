#pragma once

/**
 * @file ProjectAutosave.h
 * @brief The project file follows its options: render settings, preferences, gizmo pivot...
 *
 * Twice a second, while no control is being dragged, the project is written to text; when the
 * text is not the one on disk the file is saved. No panel has to report its changes, so a new
 * settings section is saved without wiring.
 *
 * While a game runs nothing is written: what the game changes (PlayChanges) is undone when it
 * stops, and a game closed by force must not leave its changes in the project. What the user
 * changed meanwhile is saved once the game stops.
 */

#include "Core/Timestep.h"

#include <string>

namespace Lunex {

	class ProjectAutosave {
	public:
		// A project was opened or created: what it has now is what is on disk
		void Reset();
		// paused: a game runs (or anything else whose changes must not reach the file)
		void Update(Timestep ts, bool paused);

	private:
		float m_Elapsed = 0.0f;
		std::string m_Saved;
	};

}
