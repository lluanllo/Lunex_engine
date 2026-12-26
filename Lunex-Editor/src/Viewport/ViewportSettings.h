#pragma once

/**
 * @file ViewportSettings.h
 * @brief Options of the editor viewport chosen from its floating bar (snapping, shading, what is
 * drawn over the scene, the camera that follows the view)
 */

namespace Lunex {

	// How the viewport draws the scene
	enum class ViewportShading {
		Rendered = 0,          // the active render engine
		RenderedWireframe,     // the render with the wires of the meshes on top
		Wireframe,             // only wires, see-through (Blender wireframe)
		TriangleGroups,        // what is drawn of each mesh, in colors: its groups of triangles or its level of detail (Vulkan)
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
		// Blender's overlays: grid, outlines, light / camera / audio icons, frustums, colliders, skeletons
		bool ShowOverlays = true;
		// Transform and navigation gizmos
		bool ShowGizmos = true;
		// While editing, every canvas of the game's interface over the scene; off: just the one of the selected element
		bool ShowInterface = false;
		// While editing, the sounds of the scene from where the view is
		bool HearScene = false;
		// The camera looked through follows the view (Blender: Lock Camera to View)
		bool LockCameraToView = false;
	};

}
