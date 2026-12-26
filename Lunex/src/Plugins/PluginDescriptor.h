#pragma once

/**
 * @file PluginDescriptor.h
 * @brief The text of a <Name>.luplugin file, for the manager and for packages.
 */

#include "PluginManager.h"

namespace Lunex::Plugins {

	// file: where the text comes from; gives the folder, the default name and where Module is
	bool ParseDescriptor(const std::string& text, const std::filesystem::path& file, PluginInfo& out, std::string& error);

	// The same text with Enabled changed
	bool SetDescriptorEnabled(std::string& text, bool enabled);

}
