#pragma once

/**
 * @file OpenDocument.h
 * @brief A file open in an asset editor. Each editor lists its own (CollectDocuments), UnsavedWork asks
 * about the ones with changes.
 */

#include <filesystem>
#include <functional>
#include <vector>

namespace Lunex {

	struct OpenDocument {
		std::filesystem::path File;
		bool Changed = false;   // there are changes that are not in the file
		std::function<bool()> Save;
		// What was changed is forgotten: the file is read again when it is needed
		std::function<void()> Close;
	};
	using OpenDocuments = std::vector<OpenDocument>;

}
