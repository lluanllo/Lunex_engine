#include "stpch.h"
#include "SettingsSection.h"

#include "UI/Components/PropertyCard.h"

namespace Lunex::Settings {

	bool BeginSection(const char* title, bool defaultOpen) {
		UI::PropertyCardOptions options;
		options.DefaultOpen = defaultOpen;
		return static_cast<bool>(UI::BeginPropertyCard(title, options));
	}

	void EndSection() {
		UI::EndPropertyCard();
	}

}
