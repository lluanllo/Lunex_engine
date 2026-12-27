#pragma once

/**
 * @file SculptToolbar.h
 * @brief Left side of the viewport in Sculpt mode (where Object mode shows the pivot and
 * orientation buttons): one button with its picture per brush, group by group, in as many columns as the height of
 * the viewport asks for.
 */

#include "Core/Core.h"
#include "Terrain/Brushes/TerrainBrush.h"

#include <glm/glm.hpp>

#include <array>

namespace Lunex {

	class SculptSession;
	class Texture2D;

	class SculptToolbar {
	public:
		void LoadIcons();
		void OnImGuiRender(SculptSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, bool enabled);

	private:
		std::array<Ref<Texture2D>, static_cast<size_t>(Terrain::BrushType::Count)> m_Icons;
	};

}
