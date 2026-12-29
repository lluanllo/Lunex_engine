#pragma once

/**
 * @file MessageDialog.h
 * @brief The editor's question box: an icon on a tinted badge, a title, the question, a muted
 * detail and the answers in a row at the right.
 */

#include "UI/Icons/Icons.h"

#include <functional>
#include <span>
#include <string>

namespace Lunex::UI {

	struct DialogButton {
		const char* Label;
		enum Kind { Primary, Plain, Danger } Look;
	};

	// Call every frame while the question is up: it opens itself. Returns the button pressed, or -1.
	// Enter: the first Primary or Danger button. Escape: the last one, unless it is Danger
	// (a key meant to back out must not destroy anything). `more`: drawn under the detail
	int DrawMessageDialog(const char* id, Icon icon, ImU32 color, const std::string& title, const std::string& text,
		const std::string& detail, std::span<const DialogButton> buttons, const std::function<void()>& more = {});

}
