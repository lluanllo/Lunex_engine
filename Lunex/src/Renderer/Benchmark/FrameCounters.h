#pragma once

namespace Lunex {

	// What the renderers drew in the frame, to FrameProfiler. Once per frame, after the scene is
	// rendered (and before the previews of the editor, which would count too)
	void ReportFrameCounters();

}
