#pragma once

/**
 * @file AssetPack.h
 * @brief The Lunex asset pack (.lnxpak): every file a game needs in one file.
 *
 * A pack holds folders ("mounts") under a name each: the project, the engine assets,
 * and any folder outside them that the project points to. Files are zlib-compressed
 * (formats that are already compressed are stored as they are).
 *
 * Scenes and materials keep absolute paths of the machine where they were made. When
 * the pack is written, a path inside a mount becomes a token; when it is extracted,
 * the token becomes the folder where that mount was extracted. So the loaders read
 * the game from any folder, on any machine, without knowing about the pack.
 *
 * Files keep their write time, so what was made from them (Cache/) is still good where they are extracted.
 *
 * Layout: header, file data, table of entries at the end (offset in the header).
 */

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	namespace AssetPack {

		constexpr const char* kExtension = ".lnxpak";
		constexpr const char* kManifestEntry = "lunex.manifest";

		// Called with the fraction done (0..1) and what is being done
		using Progress = std::function<void(float, const std::string&)>;

		// The text of a token for a mount, as it is stored in the pack
		std::string MountToken(size_t mount);

		// Replaces every path under one of the folders (any case, / or \ or \\ separators)
		// with replacements[i]. Returns how many paths were replaced.
		size_t ReplacePaths(std::string& text, const std::vector<std::filesystem::path>& folders,
			const std::vector<std::string>& replacements);

		// Absolute paths (C:/... or C:\...) written in a text, as they are found
		std::vector<std::string> FindAbsolutePaths(const std::string& text);

		// True if the file is text (no NUL bytes) and could hold paths
		bool IsTextFile(const std::filesystem::path& path, const std::string& contents);

		struct Entry {
			std::string Path;          // in the pack: "<mount>/<relative path>", forward slashes
			uint64_t Offset = 0;
			uint64_t PackedSize = 0;
			uint64_t Size = 0;
			uint32_t Flags = 0;
			int64_t Time = 0;          // when the file was written; 0: not known (texts, packs of version 1)
		};

		enum EntryFlags : uint32_t {
			Compressed = 1u << 0,
			HasMountTokens = 1u << 1
		};

		class Writer {
		public:
			// A folder of the pack: its files go under name/, paths into it become tokens
			size_t AddMount(const std::string& name, const std::filesystem::path& source);
			// `instead`: what the pack holds in its place, with its name and write time (empty: the file)
			void AddFile(size_t mount, const std::filesystem::path& file, const std::string& instead = {});
			void AddText(const std::string& packPath, const std::string& text);

			const std::vector<std::filesystem::path>& MountSources() const { return m_Sources; }
			const std::vector<std::string>& MountNames() const { return m_Names; }
			size_t FileCount() const { return m_Files.size() + m_Texts.size(); }

			bool Write(const std::filesystem::path& output, uint64_t buildId, std::string& error,
				const Progress& progress = {}) const;

		private:
			struct File { size_t Mount; std::filesystem::path Source; std::string Instead; };
			std::vector<std::string> m_Names;
			std::vector<std::filesystem::path> m_Sources;
			std::vector<File> m_Files;
			std::vector<std::pair<std::string, std::string>> m_Texts;
		};

		struct Contents {
			uint64_t BuildId = 0;
			std::vector<std::string> Mounts;
			std::vector<Entry> Entries;
		};

		bool ReadTable(const std::filesystem::path& pack, Contents& contents, std::string& error);
		bool ReadEntry(const std::filesystem::path& pack, const Entry& entry, std::string& data, std::string& error);

		// Writes the files under destination/<mount>/, tokens replaced by those folders.
		// Does nothing if destination already holds this build of the pack.
		// inUse: while it is kept, no other build is unpacked over this one, in any process.
		bool Extract(const std::filesystem::path& pack, const std::filesystem::path& destination, std::string& error,
			const Progress& progress = {}, std::shared_ptr<void>* inUse = nullptr);

	}

}
