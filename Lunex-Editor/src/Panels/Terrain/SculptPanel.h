#pragma once

/**
 * @file SculptPanel.h
 * @brief The brushes of Sculpt mode: shown while the viewport is in Sculpt mode. Every brush
 * keeps its own settings (radius, strength, falloff and what is particular to it). The terrain
 * itself (size, resolution, presets) is set in its component.
 */

#include "Scene/Entity.h"

namespace Lunex {

	class SculptSession;

	class SculptPanel {
	public:
		void OnImGuiRender(SculptSession& session, Entity terrain);

	private:
		void DrawBrushes(SculptSession& session);
		void DrawSettings(SculptSession& session);
	};

}
