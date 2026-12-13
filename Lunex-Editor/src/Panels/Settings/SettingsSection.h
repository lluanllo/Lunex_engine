#pragma once

/**
 * @file SettingsSection.h
 * @brief A group of options in a settings page: the same card as a component in the
 * Properties panel (UI::BeginPropertyCard).
 *
 *   if (Settings::BeginSection("Bloom")) {
 *       ...fields...
 *       Settings::EndSection();
 *   }
 */

namespace Lunex::Settings {

	// Call EndSection only when it returned true
	bool BeginSection(const char* title, bool defaultOpen = true);
	void EndSection();

}
