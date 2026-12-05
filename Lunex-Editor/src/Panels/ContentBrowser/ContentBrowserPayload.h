#pragma once

/**
 * @file ContentBrowserPayload.h
 * @brief What a drag out of the Content Browser carries. Every drop target of the editor
 * (inspectors, viewport, node editors) reads this, so it lives apart from the panel.
 *
 * "CONTENT_BROWSER_ITEM"  : one ContentBrowserPayload
 * "CONTENT_BROWSER_ITEMS" : several items, one full path per line
 */

#include <filesystem>

namespace Lunex {

	// Asset folder of the editor when no project is open (defined in ContentBrowserPanel.cpp)
	extern const std::filesystem::path g_AssetPath;

	struct ContentBrowserPayload {
		char FilePath[512];      // full path of the file
		char RelativePath[512];  // path relative to the asset folder
		char Extension[32];      // lowercase with the dot, e.g. ".png"
		bool IsDirectory;
		int ItemCount;           // always 1
	};

}
