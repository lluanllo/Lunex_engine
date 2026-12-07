#pragma once

/**
 * @file ProjectSettings.h
 * @brief Every block of options a project saves (SettingsSection), by key.
 *
 * Systems register their section once (engine: render, post processing, path tracer, physics;
 * editor: outline, grid, gizmos, viewport...). The project file stores each one under its key in
 * the Project map. Loading a project applies every registered section (defaults for the ones the
 * file lacks); sections nobody registered (a newer editor, a tool) are kept as they were and
 * written back unchanged. A section registered after the project was loaded gets its values then.
 */

#include "SettingsSection.h"

#include <set>
#include <string>

namespace YAML { class Emitter; class Node; }

namespace Lunex {

	namespace ProjectSettings {

		// Adds or replaces the section of that key and applies the loaded project's values to it
		void Register(SettingsSection section);
		// The registered section of that key, or null
		const SettingsSection* Find(const std::string& key);

		// Inside the Project map: one key per section
		void Save(YAML::Emitter& out);
		// The Project map; `reserved`: keys of the project itself (name, scenes...), not sections
		void Load(const YAML::Node& project, const std::set<std::string>& reserved);
		// New project: every section back to its defaults
		void LoadDefaults();

	}

}
