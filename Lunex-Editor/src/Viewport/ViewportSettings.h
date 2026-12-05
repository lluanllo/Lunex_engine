#pragma once

/**
 * @file ViewportSettings.h
 * @brief Options of the editor viewport chosen from its floating bar (snapping, shading)
 */

namespace Lunex {

	// How the viewport draws the scene
	enum class ViewportShading {
		Rendered = 0,          // the active render engine
		RenderedWireframe,     // the render with the wires of the meshes on top
		Wireframe,             // only wires, see-through (Blender wireframe)
	};

	struct SnapSettings {
		bool Enabled = false;          // Ctrl while transforming inverts it
		float Translate = 0.5f;        // world units
		float Rotate = 15.0f;          // degrees
		float Scale = 0.1f;            // factor steps
	};

	struct ViewportSettings {
		SnapSettings Snap;
		ViewportShading Shading = ViewportShading::Rendered;
	};

}
