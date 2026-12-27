#pragma once

/**
 * @file FileCache.h
 * @brief Shared, path-keyed cache of file assets that reloads a file when it changes on disk
 * (and keeps an asset that has unsaved edits).
 *
 * The disk is asked about a file every kInterval at most: a crowd asks for the same clips many
 * times a frame.
 */

#include "Core/Core.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>

namespace Lunex {

	template<typename T>
	class FileCache {
	public:
		// Load: Ref<T>(const path&). Dirty: bool(const T&)
		template<typename Load, typename Dirty>
		Ref<T> Get(const std::filesystem::path& path, Load&& load, Dirty&& dirty) {
			const auto now = std::chrono::steady_clock::now();
			std::scoped_lock lock(m_Mutex);
			Seen& seen = m_Seen[path.native()];
			if (seen.What && seen.What->Value && now - seen.When < kInterval) return seen.What->Value;
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(path, ec);
			if (ec) { seen.What = nullptr; return nullptr; }
			Entry& e = m_Entries[Key(path)];
			seen = { &e, now };
			if (e.Value && (e.Time == time || dirty(*e.Value))) return e.Value;
			if (Ref<T> loaded = load(path)) { e.Value = loaded; e.Time = time; }
			return e.Value;
		}
		// After saving: the file on disk is what the cached asset holds
		void Saved(const std::filesystem::path& path, const Ref<T>& value) {
			std::error_code ec;
			std::scoped_lock lock(m_Mutex);
			Entry& e = m_Entries[Key(path)];
			e.Value = value;
			e.Time = std::filesystem::last_write_time(path, ec);
		}

		// Its edits are thrown away: the next Get reads the file (whoever holds the asset keeps it as it is)
		void Forget(const std::filesystem::path& path) {
			std::scoped_lock lock(m_Mutex);
			const auto it = m_Entries.find(Key(path));
			if (it != m_Entries.end()) it->second = {};
		}

		// After an asset saved itself: when it is the cached one, the new file time is its own write
		// (so the next Get keeps that object instead of loading a copy of what it just wrote)
		void SavedInPlace(const std::filesystem::path& path, const T* value) {
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(path, ec);
			if (ec) return;
			std::scoped_lock lock(m_Mutex);
			auto it = m_Entries.find(Key(path));
			if (it != m_Entries.end() && it->second.Value.get() == value) it->second.Time = time;
		}

	private:
		static constexpr std::chrono::milliseconds kInterval{ 500 };
		struct Entry { Ref<T> Value; std::filesystem::file_time_type Time{}; };
		// By the path as it was asked for: the canonical one needs the disk. (Entries keep their address)
		struct Seen { Entry* What = nullptr; std::chrono::steady_clock::time_point When{}; };
		static std::string Key(const std::filesystem::path& p) {
			std::error_code ec;
			auto c = std::filesystem::weakly_canonical(p, ec);
			std::string s = (ec ? p : c).lexically_normal().string();
			std::transform(s.begin(), s.end(), s.begin(), ::tolower);
			return s;
		}
		std::mutex m_Mutex;
		std::unordered_map<std::string, Entry> m_Entries;
		std::unordered_map<std::filesystem::path::string_type, Seen> m_Seen;
	};
}
