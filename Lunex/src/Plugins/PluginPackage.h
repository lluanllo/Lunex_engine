#pragma once

/**
 * @file PluginPackage.h
 * @brief A plugin in one file (.lxplugin), to import it into another project.
 *
 * The file is an asset pack (Project/Export/AssetPack.h) with one mount, the plugin folder.
 * Packages come from other people: what is in them is checked before anything is written.
 */

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::Plugins {

	constexpr const char* kPackageExtension = ".lxplugin";

	struct PackageFile {
		std::string Path;          // inside the plugin folder, forward slashes
		uint64_t Size = 0;
	};

	struct PackageInfo {
		std::string Name, Version, Description, Author;
		bool EditorOnly = false;
		std::string Folder;        // Assets/Plugins/<Folder>
		std::vector<PackageFile> Files;
		uint64_t TotalSize = 0;
		bool HasCode = false;      // .cpp files: compiled and run by the editor when enabled
	};

	// Every file of the folder except compiled output, temporary and hidden files
	bool ExportPackage(const std::filesystem::path& pluginFolder, const std::filesystem::path& output, std::string& error);

	// Writes nothing
	bool ReadPackage(const std::filesystem::path& file, PackageInfo& info, std::string& error);

	// To assetsDirectory/Plugins/<Folder>. A new plugin is installed disabled; a replaced one keeps
	// its Enabled. The plugin being replaced must not be loaded.
	bool InstallPackage(const std::filesystem::path& file, const std::filesystem::path& assetsDirectory, bool replace, std::string& error);

}
