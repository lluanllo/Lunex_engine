#pragma once

/**
 * @file PluginManagerPanel.h
 * @brief Plugins > Plugin Manager: the project's plugins (Plugins/PluginManager.h), what each one
 * added, its compile errors; enable, reload after editing, create a new one from the template.
 */

#include <string>

namespace Lunex {

	class PluginManagerPanel {
	public:
		void Toggle() { m_Open = !m_Open; }
		void Open() { m_Open = true; }
		void OnImGuiRender();

	private:
		bool m_Open = false;
		char m_NewName[64] = {};
		std::string m_Message;
		bool m_MessageIsError = false;
	};

}
