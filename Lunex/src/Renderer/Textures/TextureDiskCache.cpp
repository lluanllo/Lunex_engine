#include "stpch.h"
#include "TextureDiskCache.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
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

		std::filesystem::path EntryOf(const std::filesystem::path& directory, const std::filesystem::path& source, bool color) {
			// FNV-1a of the normalized absolute path (and of the sRGB mark: its own entry)
			std::error_code ec;
			std::string key = std::filesystem::absolute(source, ec).lexically_normal().generic_string();
			std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (color) key += "|srgb";
			uint64_t hash = 1469598103934665603ull;
			for (unsigned char c : key) { hash ^= c; hash *= 1099511628211ull; }
			char name[32];
			std::snprintf(name, sizeof(name), "%016llx.lxbc", static_cast<unsigned long long>(hash));
			return directory / name;
		}

		bool Stamp(const std::filesystem::path& source, uint64_t& size, int64_t& time) {
			std::error_code ec;
			size = std::filesystem::file_size(source, ec);
			if (ec) return false;
			time = std::filesystem::last_write_time(source, ec).time_since_epoch().count();
			return !ec;
		}
	}

	bool Read(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, BlockCompression::Image& out) {
		if (directory.empty()) return false;
		uint64_t size = 0;
		int64_t time = 0;
		if (!Stamp(source, size, time)) return false;
		std::ifstream file(EntryOf(directory, source, color), std::ios::binary);
		if (!file) return false;
		Header h;
		if (!file.read(reinterpret_cast<char*>(&h), sizeof(h))) return false;
		if (h.Magic != kMagic || h.Version != kVersion || h.SourceSize != size || h.SourceTime != time || h.LevelCount == 0 || h.LevelCount > 32) return false;

		BlockCompression::Image image;
		image.Width = h.Width;
		image.Height = h.Height;
		image.Format = static_cast<RHI::TextureFormat>(h.Format);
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
