#pragma once

/**
 * @file AudioWaveformLoader.h
 * @brief Waveforms of sound files for the content browser. Files are decoded on a job worker,
 * one at a time: a long music file takes a lot of memory while it is decoded.
 */

#include "Audio/Loudness.h"

#include <glm/glm.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct Waveform {
		std::vector<glm::vec2> Columns;   // min / max, normalised to the peak
		float Seconds = 0.0f;
		Loudness Loud;
	};

	class AudioWaveformLoader {
	public:
		// The waveform of an audio file or of the first clip of a .luaudio, or nullptr while it
		// decodes (or when it can't be read). Main thread only.
		std::shared_ptr<const Waveform> Get(const std::filesystem::path& path);

		void Forget(const std::filesystem::path& path);
		void Clear();

		static constexpr int Columns = 96;

	private:
		struct Entry {
			std::shared_ptr<const Waveform> Result;
			std::filesystem::path Source;   // the file that is decoded
			std::filesystem::file_time_type FileTime{}, SourceTime{};
			std::chrono::steady_clock::time_point Checked{};
			bool Done = false;              // decoded, or it cannot be
		};
		struct Pending {
			std::atomic<bool> Done{ false };
			std::string Key;
			std::filesystem::path Source;
			std::filesystem::file_time_type SourceTime{};
			std::shared_ptr<const Waveform> Result;
		};

		void Refresh(Entry& entry, const std::filesystem::path& path);
		void Schedule(const std::string& key, const Entry& entry);
		void Collect();

		std::unordered_map<std::string, Entry> m_Entries;
		std::shared_ptr<Pending> m_Job;   // the only decode in flight
	};

}
