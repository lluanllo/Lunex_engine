#pragma once

/**
 * @file SettingsPanel.h
 * @brief The Settings panel, like Blender's properties editor: a column of page icons on the
 * left and the page's option cards on the right. The pages (Pages/) hold the options; this
 * only lays them out.
 */

#include "SettingsPage.h"

#include <memory>
#include <vector>

namespace Lunex {

	class SettingsPanel {
	public:
		SettingsPanel();
		~SettingsPanel();

		void OnImGuiRender();
		SettingsContext& GetContext() { return m_Context; }

	private:
		void DrawPageColumn();
		void DrawPage();

		std::vector<std::unique_ptr<SettingsPage>> m_Pages;
		size_t m_Active = 0;
		SettingsContext m_Context;
	};

}
