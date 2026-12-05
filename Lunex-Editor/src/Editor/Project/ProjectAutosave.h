#pragma once

/**
 * @file ProjectAutosave.h
 * @brief The project file follows its options: render settings, preferences, gizmo pivot...
 *
 * Twice a second, while no control is being dragged, the project is written to text; when the
 * text is not the one on disk the file is saved. No panel has to report its changes, so a new
 * settings section is saved without wiring.
 */

#include "Core/Timestep.h"

#include <string>

namespace Lunex {

	class ProjectAutosave {
	public:
		// A project was opened or created: what it has now is what is on disk
		void Reset();
		void Update(Timestep ts);

	private:
		float m_Elapsed = 0.0f;
		std::string m_Saved;
	};

}
