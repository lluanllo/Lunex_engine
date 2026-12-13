#pragma once

/**
 * @file PhysicsPage.h
 * @brief Settings page "Physics": gravity, simulation steps, continuous collision, debug and statistics.
 */

#include "Panels/Settings/SettingsPage.h"

namespace Lunex {

	class PhysicsPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "Physics"; }
		const char* GetTooltip() const override { return "Physics: gravity and simulation"; }
		UI::Icon GetIcon() const override { return UI::Icon::Physics; }
		void Draw(const SettingsContext& context) override;
	};

}
