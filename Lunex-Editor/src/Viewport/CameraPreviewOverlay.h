#pragma once

/**
 * @file CameraPreviewOverlay.h
 * @brief What the selected camera sees, in the bottom right corner of the viewport
 */

#include "Core/Core.h"
#include "ViewportProjection.h"

namespace Lunex {

	class Framebuffer;

	class CameraPreviewOverlay {
	public:
		static void Draw(const Ref<Framebuffer>& preview, const ViewportRect& viewport);
	};

}
