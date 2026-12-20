#pragma once

/**
 * @file MusicEditorPanel.h
 * @brief Editor of a dynamic music asset (.lumusic): tempo, sections and their layers, transitions,
 *        stingers, and a preview where game parameters and states can be tried
 */

#include "Audio/AudioMusic.h"

#include <filesystem>
#include <string>

namespace Lunex {

	class MusicEditorPanel {
	public:
		MusicEditorPanel() { s_Instance = this; }
		~MusicEditorPanel() { if (s_Instance == this) s_Instance = nullptr; }

		void Open(const std::filesystem::path& path);
		void OnImGuiRender();

		static MusicEditorPanel* Get() { return s_Instance; }
		// New asset in a folder (NewMusic.lumusic)
		static std::filesystem::path CreateIn(const std::filesystem::path& folder);

	private:
		void DrawToolbar();
		void DrawTimeline();
		void DrawSettings(bool& changed);
		void DrawSections(bool& changed);
		void DrawTransitions(bool& changed);
		void DrawStingers(bool& changed);
		void DrawPreview();
		bool Previewing() const;

		Ref<MusicAsset> m_Asset;
		std::filesystem::path m_Path;
		int m_Section = 0;
		bool m_Open = false, m_Dirty = false;
		int m_Focus = 0;
		static inline MusicEditorPanel* s_Instance = nullptr;
	};

}
