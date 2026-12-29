#pragma once

/**
 * @file PluginManagerPanel.h
 * @brief Plugins > Plugin Manager: the project's plugins (Plugins/PluginManager.h), what each one
 * added, its compile errors; enable, reload after editing, create a new one from the template,
 * import and export packages (Plugins/PluginPackage.h).
 */

#include "Plugins/PluginPackage.h"

#include <filesystem>
#include <string>

namespace Lunex {

	class PluginManagerPanel {
	public:
		void Toggle() { m_Open = !m_Open; }
		void Open() { m_Open = true; }
		void OnImGuiRender();

		// Shows what a package has and asks before installing it (also dropped on the editor's window)
		void OpenPackage(const std::filesystem::path& file);

	private:
		void Report(bool ok, const std::string& message) { m_Message = message; m_MessageIsError = !ok; }
		void ChoosePackage();
		void ImportModal();
		void NewPopup();

		bool m_Open = false;
		char m_NewName[64] = {};
		std::string m_Message;
		bool m_MessageIsError = false;
		std::filesystem::path m_PackageFile;   // being imported
		Plugins::PackageInfo m_Package;
		bool m_OpenImport = false;
	};

}
