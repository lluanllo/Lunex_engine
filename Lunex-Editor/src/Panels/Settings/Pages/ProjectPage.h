#pragma once

/**
 * @file ProjectPage.h
 * @brief Settings page "Project": the scene the game (and the editor) starts with, and its loading screen.
 */

#include "LoadingScreenSection.h"
#include "Panels/Settings/SettingsPage.h"

#include <string>
#include <vector>

namespace Lunex {

	class ProjectPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "Project"; }
		const char* GetTooltip() const override { return "Project: start scene, loading screen"; }
		UI::Icon GetIcon() const override { return UI::Icon::AssetScene; }
		void Draw(const SettingsContext& context) override;

	private:
		LoadingScreenSection m_LoadingScreen;
		std::vector<std::string> m_Scenes;   // listed when the selector opens
	};

}
