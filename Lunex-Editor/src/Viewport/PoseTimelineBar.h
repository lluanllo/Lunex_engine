#pragma once

/**
 * @file PoseTimelineBar.h
 * @brief Bottom of the viewport in Pose mode, a small Blender timeline: the clip being posed,
 * play / step, a frame ruler with the keys of the selected bones (diamonds), Insert Key with its
 * channels, Delete Key, Auto Keying (the record button) and Reset Pose.
 */

#include "ViewportProjection.h"

namespace Lunex {

	class PoseSession;

	class PoseTimelineBar {
	public:
		void Draw(PoseSession& session, const ViewportRect& viewport, bool enabled);
		bool IsOver() const { return m_Over; }

	private:
		bool m_Over = false;
		bool m_Scrubbing = false;
	};

}
