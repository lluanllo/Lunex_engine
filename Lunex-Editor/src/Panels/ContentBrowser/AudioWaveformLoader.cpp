#include "stpch.h"
#include "AudioWaveformLoader.h"

#include "Audio/AudioAsset.h"
#include "Core/JobSystem/JobSystem.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace Lunex {

	namespace {
		std::shared_ptr<const Waveform> Build(const std::filesystem::path& source) {
			// Decode, not Get: thumbnails must not fill the cache of decoded sounds
			const auto pcm = AudioDecoder::Decode(source);
			if (!pcm) return nullptr;
			auto wave = std::make_shared<Waveform>();
			wave->Seconds = pcm->Seconds();
			wave->Columns = AudioDecoder::Waveform(*pcm, AudioWaveformLoader::Columns);
			wave->Loud = Loudness::Measure(pcm->Samples.data(), pcm->Frames, pcm->Channels, pcm->SampleRate);

			float peak = 0.0f;
			for (const glm::vec2& c : wave->Columns) peak = std::max({ peak, std::abs(c.x), std::abs(c.y) });
			if (peak > 0.0001f)   // silence stays flat instead of showing its noise
				for (glm::vec2& c : wave->Columns) c /= peak;
			return wave;
		}
	}

	std::shared_ptr<const Waveform> AudioWaveformLoader::Get(const std::filesystem::path& path) {
		Collect();
		const std::string key = path.string();
		Entry& entry = m_Entries[key];

		// Not every frame: there can be many sounds in a folder
		const auto now = std::chrono::steady_clock::now();
		if (now - entry.Checked >= std::chrono::seconds(1)) {
			entry.Checked = now;
			Refresh(entry, path);
		}
		if (!entry.Done && !m_Job) Schedule(key, entry);
		return entry.Result;
	}

	void AudioWaveformLoader::Refresh(Entry& entry, const std::filesystem::path& path) {
		std::error_code ec;
		std::filesystem::path source = path;
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (ext == ".luaudio") {
			// The asset is read again only when it changes, so a broken one is reported once
			const auto time = std::filesystem::last_write_time(path, ec);
			source = entry.Source;
			if (ec || time != entry.FileTime) {
				entry.FileTime = time;
				const Ref<AudioAsset> asset = AudioAsset::GetOrLoad(path);
				source = asset && !asset->FirstFile().empty() ? AudioAsset::Resolve(asset->FirstFile()) : std::filesystem::path();
			}
		}

		const auto time = std::filesystem::last_write_time(source, ec);
		if (source != entry.Source || time != entry.SourceTime) {
			entry.Source = source;
			entry.SourceTime = time;
			entry.Result = nullptr;
			entry.Done = false;
		}
		if (ec) {
			entry.Result = nullptr;
			entry.Done = true;
		}
	}

	void AudioWaveformLoader::Schedule(const std::string& key, const Entry& entry) {
		auto job = std::make_shared<Pending>();
		job->Key = key;
		job->Source = entry.Source;
		job->SourceTime = entry.SourceTime;
		m_Job = job;
		auto decode = [job]() {
			// A file too large for memory must not leave the queue stuck
			try { job->Result = Build(job->Source); }
			catch (const std::exception&) {}
			job->Done.store(true, std::memory_order_release);
		};
		if (JobSystem::IsInitialized()) JobSystem::Get().Schedule(decode, nullptr, nullptr, JobPriority::Low);
		else decode();
	}

	// For whichever file it was: the one asked for may not be on screen any more
	void AudioWaveformLoader::Collect() {
		if (!m_Job || !m_Job->Done.load(std::memory_order_acquire)) return;
		auto entry = m_Entries.find(m_Job->Key);
		if (entry != m_Entries.end() && entry->second.Source == m_Job->Source && entry->second.SourceTime == m_Job->SourceTime) {
			entry->second.Result = m_Job->Result;
			entry->second.Done = true;
		}
		m_Job.reset();
	}

	void AudioWaveformLoader::Forget(const std::filesystem::path& path) {
		m_Entries.erase(path.string());
	}

	void AudioWaveformLoader::Clear() {
		// The running decode is kept, so there is still only one; its result finds no entry
		m_Entries.clear();
	}

}
