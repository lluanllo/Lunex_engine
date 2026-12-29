#pragma once

/**
 * @file ModelCache.h
 * @brief Imported models kept in the project's Cache/Models, so assimp reads each file once.
 *
 * One entry per source file and import options (the key has the path from the project folder, so a
 * moved project keeps its entries). It is used only while the source, and the files the source takes
 * geometry or materials from (.bin of a glTF, .mtl of an OBJ), have the size and write time they had,
 * and the format and importer versions are the same. A damaged entry is ignored and written again.
 */

#include "ModelData.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::ModelCache {

	struct FileStamp {
		std::string Path;      // from the source's folder; empty: the source itself
		uint64_t Size = 0;     // 0 and 0: not there
		int64_t Time = 0;
	};

	// The source and its companions as they are now (taken before the import, so a change during it shows).
	// Empty when the source cannot be read
	std::vector<FileStamp> Stamp(const std::filesystem::path& source);

	// False when there is no entry, or it is out of date or damaged
	bool Read(const std::filesystem::path& directory, const std::filesystem::path& projectDirectory,
		const std::filesystem::path& source, const ModelImportOptions& options, uint32_t importer, ModelData& out);

	struct Entry {
		std::filesystem::path File;
		std::filesystem::path Source;
	};
	// The entries of sources of the project that Read would use now, by their first bytes (for an exported game)
	std::vector<Entry> Current(const std::filesystem::path& directory, const std::filesystem::path& projectDirectory);

	// Written aside and renamed; failures only mean the next load imports again
	void Write(const std::filesystem::path& directory, const std::filesystem::path& projectDirectory,
		const std::filesystem::path& source, const ModelImportOptions& options, uint32_t importer,
		const std::vector<FileStamp>& stamps, const ModelData& data);

}
