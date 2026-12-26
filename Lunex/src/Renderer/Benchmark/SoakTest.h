#pragma once

/**
 * @file SoakTest.h
 * @brief Long unattended run of a scene in the editor: does it stay up, steady and within its memory?
 *
 *   LUNEX_SOAK=<folder>              where it writes soak.csv (one row per second), events.txt and images
 *   LUNEX_SOAK_SCENE=<scene>         relative to the assets (default: the start scene)
 *   LUNEX_SOAK_SECONDS=<n>           length (default 600)
 *   LUNEX_SOAK_STRESS=1              also leaves and enters play mode, changes samples, scale and engine settings now and then
 *   LUNEX_SOAK_SIZE=<w>x<h>          size of the rendered image (default: the viewport)
 *   LUNEX_SOAK_HITCH=<ms>            frames longer than this are taken apart in hitches.csv (default 100)
 *   LUNEX_SOAK_IMAGE_EVERY=<n>       seconds between images (default 60, 0 = none)
 *
 * The frame times are those of the whole editor. The editor closes when it ends.
 */

#include "Core/Core.h"
#include "Renderer/Pipeline/PathTracerConfig.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class Scene;

	class SoakTest {
	public:
		bool Load();
		bool IsActive() const { return m_Active; }
		// Once per frame, in real seconds
		void Update(float seconds, Scene* scene);
		void Override(uint32_t& width, uint32_t& height) const { if (m_Started && m_Width > 0 && m_Height > 0) { width = m_Width; height = m_Height; } }

		std::function<void(const std::filesystem::path&)> OnOpenScene;
		std::function<void()> OnPlay, OnStop, OnFinished;

	private:
		void Row(Scene* scene);
		void Event(const std::string& text);

		bool m_Active = false, m_Started = false, m_Playing = false, m_Stress = false;
		std::filesystem::path m_Output, m_Scene;
		float m_Seconds = 600.0f, m_ImageEvery = 60.0f, m_Hitch = 100.0f;
		float m_Wait = 0.0f, m_Time = 0.0f, m_Second = 0.0f, m_NextImage = 5.0f, m_NextStress = 45.0f;
		uint32_t m_Width = 0, m_Height = 0;
		int m_StressStep = 0, m_Settle = 60, m_Rows = 0;
		PathTracerConfig m_Settings;                  // of the project: given back at the end
		std::vector<float> m_Frames;
		std::string m_Csv, m_FrameLog;
	};

}
