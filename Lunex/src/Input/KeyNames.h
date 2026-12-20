#pragma once

/**
 * @file KeyNames.h
 * @brief The keys a game can ask for, by name ("E", "Space", "Left Shift"): the drop-downs of the
 * blueprints and of the Interactor.
 */

#include <string>
#include <vector>

namespace Lunex::KeyNames {

	const std::vector<std::string>& All();
	// Its code; -1 when no key has that name
	int Find(const std::string& name);
	bool IsDown(const std::string& name);

}
