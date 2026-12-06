#pragma once

/**
 * @file RenderSections.h
 * @brief Groups of the Render settings page kept out of the page itself.
 */

namespace Lunex::RenderSections {

	// Motion blur and light shafts: effects of the camera on the final image, raster and path tracer alike
	void DrawCameraEffects();
	// None, FXAA or temporal anti-aliasing of the raster image
	void DrawAntiAliasing();

}
