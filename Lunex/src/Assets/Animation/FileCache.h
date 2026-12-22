#pragma once

/**
 * @file FileCache.h
 * @brief Shared, path-keyed cache of file assets that reloads a file when it changes on disk
 * (and keeps an asset that has unsaved edits).
 */

#include "Core/Core.h"

#include <algorithm>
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
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(path, ec);
			if (ec) return nullptr;
			std::scoped_lock lock(m_Mutex);
			Entry& e = m_Entries[Key(path)];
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
		struct Entry { Ref<T> Value; std::filesystem::file_time_type Time{}; };
		static std::string Key(const std::filesystem::path& p) {
			std::error_code ec;
			auto c = std::filesystem::weakly_canonical(p, ec);
			std::string s = (ec ? p : c).lexically_normal().string();
			std::transform(s.begin(), s.end(), s.begin(), ::tolower);
			return s;
		}
		std::mutex m_Mutex;
		std::unordered_map<std::string, Entry> m_Entries;
	};
}
