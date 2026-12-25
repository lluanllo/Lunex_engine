#pragma once

/**
 * @file ViewportOverlayBar.h
 * @brief Floating buttons of the viewport: snapping (with its steps), the camera that follows the
 * view, overlays and gizmos, shading mode
 */

#include "ViewportProjection.h"
#include "ViewportSettings.h"

namespace Lunex {

	// One-shot buttons of the bar (the toggles live in ViewportSettings)
	enum class ViewportBarAction { None, CameraToView };

	class ViewportOverlayBar {
	public:
		ViewportBarAction Draw(ViewportSettings& settings, const ViewportRect& viewport, bool enabled);
		// Room it takes at the right of the viewport, the margin included (the play buttons stay out of it)
		static float ReservedWidth(float viewportWidth);
		// Mouse over the bar or its popup (clicks there must not pick entities)
		bool IsOver() const { return m_Over; }

	private:
		bool m_Over = false;
	};

}
