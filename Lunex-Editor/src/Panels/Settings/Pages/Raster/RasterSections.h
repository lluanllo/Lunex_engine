#pragma once

/**
 * @file RasterSections.h
 * @brief The groups of the Raster settings page that do not fit in the page itself.
 */

namespace Lunex::RasterSections {

	// Bloom, vignette, chromatic aberration, emissive lighting, ambient occlusion, GI, lens flare, SSR
	void DrawEffects();
	// Shadow maps: global, directional cascades, spot and point lights
	void DrawShadows();

}
