#pragma once

/**
 * @file ViewportModeSelector.h
 * @brief Top-left corner of the viewport, like Blender's 3D view header: the interaction mode
 * (Object / Sculpt / Pose / Weight Paint) and, in Sculpt mode, a row below with the settings of the brush in use
 * (radius, strength, falloff, spacing and its own). The brushes are on the left (SculptToolbar),
 * their texture at the bottom (SculptTextureBar).
 */

#include "ViewportProjection.h"

#include "Scene/Entity.h"

namespace Lunex {

	class ScatterTool;
	class SculptSession;

	class ViewportModeSelector {
	public:
		void Draw(SculptSession& session, ScatterTool& scatter, Entity active, const ViewportRect& viewport, bool enabled);
		// Mouse over it or its popup (clicks there are not picks or strokes)
		bool IsOver() const { return m_Over; }
		// Bottom of what it drew (the view name goes under it)
		float GetBottom() const { return m_Bottom; }

	private:
		void DrawBrushSettings(SculptSession& session);
		void DrawPoseInfo(Entity active);
		void DrawWeightHeader();
		void DrawWeightSettings();

		bool m_Over = false;
		float m_Bottom = 0.0f;
		float m_WrapX = 1e9f;   // where the settings rows wrap
	};

}
