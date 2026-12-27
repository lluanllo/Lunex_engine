#pragma once

/**
 * @file AudioMixerPanel.h
 * @brief Audio window: mixer buses, events, game parameters, voices in use and Wwise
 */

#include "Audio/AudioEngine.h"
#include "Panels/ContentBrowser/AudioWaveformLoader.h"

#include <string>

namespace Lunex {

	class AudioMixerPanel {
	public:
		void OnImGuiRender();
		void Toggle() { m_Open = !m_Open; }
		void Open() { m_Open = true; }

	private:
		void DrawMixer();
		void DrawEvents();
		void DrawRouting();
		void DrawVoices();
		void DrawWwise();

		AudioWaveformLoader m_Waves;
		bool m_Open = false;
		bool m_Dirty = false;
		float m_SaveTimer = 0.0f;
		int m_FxBus = -1;
		char m_NewBus[48] = {};
		char m_Filter[64] = {};
		char m_NewParameter[48] = {};
		char m_NewSnapshot[48] = {};
	};

}
