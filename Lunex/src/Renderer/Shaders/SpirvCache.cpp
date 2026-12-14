#include "stpch.h"
#include "SpirvCache.h"

#include <atomic>
#include <cstdio>
#include <fstream>

namespace Lunex::SpirvCache {

	namespace fs = std::filesystem;

	namespace {
		// Raise when the compile options change in a way the key does not see
		constexpr const char* kVersion = "spirv-cache-1";
		constexpr uint32_t kSpirvMagic = 0x07230203u;

		struct Hash128 {
			uint64_t A = 1469598103934665603ull;   // FNV-1a offset basis
			uint64_t B = 0x9E3779B97F4A7C15ull;    // second lane, other seed and mix
			void Add(const void* data, size_t size) {
				const auto* p = static_cast<const unsigned char*>(data);
				for (size_t i = 0; i < size; ++i) {
					A = (A ^ p[i]) * 1099511628211ull;
					B = (B ^ p[i]) * 0x100000001B3ull;
					B ^= B >> 29;
				}
			}
			void Add(const std::string& s) {
				const uint64_t n = s.size();
				Add(&n, sizeof(n));
				Add(s.data(), s.size());
			}
		};

		fs::path FileOf(const std::string& key) { return Folder() / (key + ".spv"); }
	}

	const fs::path& Folder() {
		static const fs::path folder = "assets/cache/spirv";
		return folder;
	}

	std::string Key(const std::string& source, int kind, const std::vector<std::string>& flags) {
		Hash128 h;
		h.Add(std::string(kVersion));
		h.Add(&kind, sizeof(kind));
		for (const std::string& f : flags) h.Add(f);
		h.Add(source);
		char text[33];
		std::snprintf(text, sizeof(text), "%016llx%016llx", static_cast<unsigned long long>(h.A), static_cast<unsigned long long>(h.B));
		return text;
	}

	bool Load(const std::string& key, std::vector<uint32_t>& spirv) {
		std::ifstream in(FileOf(key), std::ios::binary | std::ios::ate);
		if (!in) return false;
		const std::streamoff size = in.tellg();
		if (size < 20 || size % 4 != 0) return false;
		spirv.resize(static_cast<size_t>(size / 4));
		in.seekg(0);
		if (!in.read(reinterpret_cast<char*>(spirv.data()), size) || spirv[0] != kSpirvMagic) {
			spirv.clear();
			return false;
		}
		return true;
	}

	void Store(const std::string& key, const std::vector<uint32_t>& spirv) {
		if (spirv.empty()) return;
		static std::atomic<uint32_t> s_Counter{ 0 };
		std::error_code ec;
		fs::create_directories(Folder(), ec);
		// Written aside and renamed, so a reader never sees half a file
		const fs::path temp = Folder() / (key + ".tmp" + std::to_string(s_Counter.fetch_add(1)));
		{
			std::ofstream out(temp, std::ios::binary | std::ios::trunc);
			if (!out) return;
			out.write(reinterpret_cast<const char*>(spirv.data()), static_cast<std::streamsize>(spirv.size() * 4));
			if (!out) { out.close(); fs::remove(temp, ec); return; }
		}
		fs::rename(temp, FileOf(key), ec);
		if (ec) fs::remove(temp, ec);
	}

}
