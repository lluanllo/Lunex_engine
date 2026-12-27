#include "stpch.h"
#include "TextureDiskCache.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

namespace Lunex::TextureDiskCache {

	namespace {
		constexpr uint32_t kMagic = 0x4342584C;   // "LXBC"
		constexpr uint32_t kVersion = 1;           // bump when the encoder changes its output

		struct Header {
			uint32_t Magic = kMagic;
			uint32_t Version = kVersion;
			uint64_t SourceSize = 0;
			int64_t SourceTime = 0;
			uint32_t Width = 0, Height = 0;
			uint32_t Format = 0;
			uint32_t LevelCount = 0;
			uint64_t DataSize = 0;
		};

		struct StoredLevel { uint32_t Width, Height; uint64_t Offset, Size; };

		std::string Lower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		// FNV-1a of the path (and of the sRGB mark: its own entry)
		std::filesystem::path EntryFor(const std::filesystem::path& directory, const std::filesystem::path& path, bool color) {
			std::string key = Lower(path.generic_string());
			if (color) key += "|srgb";
			uint64_t hash = 1469598103934665603ull;
			for (unsigned char c : key) { hash ^= c; hash *= 1099511628211ull; }
			char name[32];
			std::snprintf(name, sizeof(name), "%016llx.lxbc", static_cast<unsigned long long>(hash));
			return directory / name;
		}

		std::filesystem::path EntryOf(const std::filesystem::path& directory, const std::filesystem::path& source, bool color) {
			std::error_code ec;
			const std::filesystem::path path = std::filesystem::absolute(source, ec).lexically_normal();
			const std::filesystem::path project = std::filesystem::absolute(directory, ec).lexically_normal().parent_path().parent_path();
			const std::filesystem::path inside = std::filesystem::path(Lower(path.generic_string())).lexically_relative(Lower(project.generic_string()));
			if (inside.empty() || *inside.begin() == "..") return EntryFor(directory, path, color);
			const std::filesystem::path entry = EntryFor(directory, inside, color);
			// Entries were named after the absolute path: they are renamed, not made again
			if (!std::filesystem::exists(entry, ec)) {
				const std::filesystem::path old = EntryFor(directory, path, color);
				if (std::filesystem::exists(old, ec)) std::filesystem::rename(old, entry, ec);
			}
			return entry;
		}

		struct StandIn { char Mark[8] = { 'L', 'X', 'I', 'M', 'A', 'G', 'E', 0 }; uint64_t Size = 0; };

		// `size`: the bytes of the file, and of the image when it is a stand-in
		bool OpenStandIn(const std::filesystem::path& source, uint64_t& size) {
			if (size != sizeof(StandIn)) return false;
			StandIn read;
			std::ifstream file(source, std::ios::binary);
			if (!file.read(reinterpret_cast<char*>(&read), sizeof(read)) || std::memcmp(read.Mark, StandIn().Mark, sizeof(read.Mark)) != 0) return false;
			size = read.Size;
			return true;
		}

		bool Stamp(const std::filesystem::path& source, uint64_t& size, int64_t& time) {
			std::error_code ec;
			size = std::filesystem::file_size(source, ec);
			if (ec) return false;
			OpenStandIn(source, size);
			time = std::filesystem::last_write_time(source, ec).time_since_epoch().count();
			return !ec;
		}

		// The header of the entry, when it was made from the source as it is now
		bool Open(const std::filesystem::path& entry, const std::filesystem::path& source, std::ifstream& file, Header& h) {
			uint64_t size = 0;
			int64_t time = 0;
			if (!Stamp(source, size, time)) return false;
			file.open(entry, std::ios::binary);
			if (!file || !file.read(reinterpret_cast<char*>(&h), sizeof(h))) return false;
			return h.Magic == kMagic && h.Version == kVersion && h.SourceSize == size && h.SourceTime == time && h.LevelCount > 0 && h.LevelCount <= 32;
		}
	}

	std::filesystem::path Find(const std::filesystem::path& directory, const std::filesystem::path& source, bool color) {
		if (directory.empty()) return {};
		const std::filesystem::path entry = EntryOf(directory, source, color);
		std::ifstream file;
		Header h;
		return Open(entry, source, file, h) ? entry : std::filesystem::path();
	}

	bool Read(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, BlockCompression::Image& out) {
		if (directory.empty()) return false;
		std::ifstream file;
		Header h;
		bool other = false;
		if (!Open(EntryOf(directory, source, color), source, file, h)) {
			// Without the image nothing can be encoded: the entry of the other kind has the same texels
			if (!IsStandIn(source)) return false;
			file = std::ifstream();
			if (!Open(EntryOf(directory, source, !color), source, file, h)) return false;
			other = true;
		}

		BlockCompression::Image image;
		image.Width = h.Width;
		image.Height = h.Height;
		image.Format = static_cast<RHI::TextureFormat>(h.Format);
		if (other) {
			using F = RHI::TextureFormat;
			if (color) image.Format = image.Format == F::BC1 ? F::BC1_SRGB : image.Format == F::BC3 ? F::BC3_SRGB : image.Format;
			else image.Format = image.Format == F::BC1_SRGB ? F::BC1 : image.Format == F::BC3_SRGB ? F::BC3 : image.Format;
		}
		for (uint32_t i = 0; i < h.LevelCount; i++) {
			StoredLevel l{};
			if (!file.read(reinterpret_cast<char*>(&l), sizeof(l)) || l.Offset + l.Size > h.DataSize) return false;
			image.Levels.push_back({ l.Width, l.Height, static_cast<size_t>(l.Offset), static_cast<size_t>(l.Size) });
		}
		image.Data.resize(h.DataSize);
		if (!file.read(reinterpret_cast<char*>(image.Data.data()), static_cast<std::streamsize>(h.DataSize))) return false;
		out = std::move(image);
		return true;
	}

	std::string StandInFor(const std::filesystem::path& source) {
		StandIn made;
		int64_t time = 0;
		if (!Stamp(source, made.Size, time)) return {};
		return std::string(reinterpret_cast<const char*>(&made), sizeof(made));
	}

	bool IsStandIn(const std::filesystem::path& source) {
		std::error_code ec;
		uint64_t size = std::filesystem::file_size(source, ec);
		return !ec && OpenStandIn(source, size);
	}

	void Write(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, const BlockCompression::Image& image) {
		if (directory.empty() || !image.IsValid()) return;
		Header h;
		if (!Stamp(source, h.SourceSize, h.SourceTime)) return;
		h.Width = image.Width;
		h.Height = image.Height;
		h.Format = static_cast<uint32_t>(image.Format);
		h.LevelCount = static_cast<uint32_t>(image.Levels.size());
		h.DataSize = image.Data.size();

		std::error_code ec;
		std::filesystem::create_directories(directory, ec);
		// Written aside and renamed: a reader never sees half a file
		const std::filesystem::path entry = EntryOf(directory, source, color);
		std::filesystem::path temp = entry;
		temp += ".tmp" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));
		{
			std::ofstream file(temp, std::ios::binary | std::ios::trunc);
			if (!file) return;
			file.write(reinterpret_cast<const char*>(&h), sizeof(h));
			for (const BlockCompression::Level& l : image.Levels) {
				const StoredLevel stored{ l.Width, l.Height, l.Offset, l.Size };
				file.write(reinterpret_cast<const char*>(&stored), sizeof(stored));
			}
			file.write(reinterpret_cast<const char*>(image.Data.data()), static_cast<std::streamsize>(image.Data.size()));
			if (!file) { file.close(); std::filesystem::remove(temp, ec); return; }
		}
		std::filesystem::rename(temp, entry, ec);
		if (ec) std::filesystem::remove(temp, ec);
	}

}
