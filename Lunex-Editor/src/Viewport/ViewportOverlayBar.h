#pragma once

/**
 * @file ViewportOverlayBar.h
 * @brief Floating buttons of the viewport: snapping (with its steps) and shading mode
 */

#include "ViewportProjection.h"
#include "ViewportSettings.h"

namespace Lunex {

	class ViewportOverlayBar {
	public:
		void Draw(ViewportSettings& settings, const ViewportRect& viewport, bool enabled);
		// Mouse over the bar or its popup (clicks there must not pick entities)
		bool IsOver() const { return m_Over; }

	private:
		bool m_Over = false;
	};

}
