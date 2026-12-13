#pragma once

/**
 * @file ViewportModeSelector.h
 * @brief Top-left corner of the viewport, like Blender's 3D view header: the interaction mode
 * (Object / Sculpt) and, in Sculpt mode, the brush in use with its radius and strength.
 */

#include "ViewportProjection.h"

#include "Scene/Entity.h"

namespace Lunex {

	class SculptSession;

	class ViewportModeSelector {
	public:
		void Draw(SculptSession& session, Entity active, const ViewportRect& viewport, bool enabled);
		// Mouse over it or its popup (clicks there are not picks or strokes)
		bool IsOver() const { return m_Over; }

	private:
		void DrawBrushHeader(SculptSession& session);

		bool m_Over = false;
	};

}
