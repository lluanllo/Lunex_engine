#pragma once

/**
 * @file EmptyState.h
 * @brief What a panel shows when it has nothing to show: a picture, what is missing, how to get it and,
 * when it can be made right there, a button. In the middle of the room that is left.
 */

#include "UI/Icons/Icons.h"

namespace Lunex::UI {

	// `help`: a line for each \n, cut into more when the panel is narrow. True: the button was pressed
	bool EmptyState(Icon icon, const char* title, const char* help, const char* action = nullptr);

}
