#pragma once

/**
 * @file ScenePicture.h
 * @brief View > Take a Picture: what the viewport shows, without the editor over it, in a PNG of the
 * size that is asked for. The view takes that size for a few frames (its history settles, the path
 * tracer adds samples), then goes back to the one of its panel.
 */

#include <glm/glm.hpp>

#include <filesystem>

namespace Lunex {

	class ScenePicture {
	public:
		void Open() { m_Open = true; }
		void OnImGuiRender();   // the small window with its settings

		// Starts one with the settings of the window, in <project>/Pictures
		void Take();
		void Take(const std::filesystem::path& file, const glm::ivec2& size, int frames);   // size 0: the one of the panel

		bool IsActive() const { return m_Left > 0; }
		bool HidesOverlays() const { return IsActive() && !m_Overlays; }
		// The size to draw with: the one of the picture while it is taken
		glm::vec2 SizeOr(const glm::vec2& panel) const { return IsActive() && m_Size.x > 0 ? glm::vec2(m_Size) : panel; }
		// After the view was drawn (its commands are still being recorded)
		void AfterRender();

	private:
		bool m_Open = false, m_Overlays = false;
		int m_SizeChoice = 0, m_Frames = 60;
		glm::ivec2 m_Size{ 0 };
		int m_Left = 0;
		std::filesystem::path m_File, m_Last;
	};

}
