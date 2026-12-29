#pragma once

/**
 * @file AudioEditorPanel.h
 * @brief Editor of a sound asset (.luaudio) and player of any audio file, with its waveform
 */

#include "Audio/AudioEngine.h"
#include "Audio/Loudness.h"

#include <filesystem>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class AudioEditorPanel {
	public:
		AudioEditorPanel() { s_Instance = this; }
		~AudioEditorPanel() { if (s_Instance == this) s_Instance = nullptr; }

		// An asset with a sound graph opens in its editor. `settings`: here in any case (volume, bus, distance)
		void Open(const std::filesystem::path& path, bool settings = false);
		void OnImGuiRender();

		static AudioEditorPanel* Get() { return s_Instance; }
		// Asset with one or more files, next to the first one
		static std::filesystem::path CreateFromFiles(const std::vector<std::filesystem::path>& files);

	private:
		struct Wave { std::vector<glm::vec2> Columns; float Seconds = 0.0f; std::string Info; std::future<std::shared_ptr<AudioPcm>> Loading; bool Started = false, Failed = false; };
		// How loud each stretch of a file is, measured apart
		struct Level { Loudness Is; std::future<Loudness> Measuring; bool Known = false; };
		const Level& GetLevel(const std::filesystem::path& file, const AudioSlice& slice);
		bool MatchLevels();
		Wave& GetWave(const std::filesystem::path& file);
		// The ends of the slice are dragged on it. True when they were
		bool DrawWave(const std::filesystem::path& file, float height, AudioSlice* slice, float volume);
		void DrawProperties();
		bool DrawClips();
		bool DrawModulations();

		Ref<AudioAsset> m_Asset;
		std::filesystem::path m_Path;
		std::unordered_map<std::string, Wave> m_Waves;
		std::unordered_map<std::string, Level> m_Levels;
		int m_Dragging = 0;                                 // 1: the start of the slice, 2: its end
		AudioVoice m_Voice = 0;
		int m_Selected = 0;
		bool m_Open = false, m_Dirty = false, m_IsAsset = false;
		int m_Focus = 0;
		static inline AudioEditorPanel* s_Instance = nullptr;
	};

}
