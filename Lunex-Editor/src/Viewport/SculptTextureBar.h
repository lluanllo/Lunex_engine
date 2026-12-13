#pragma once

/**
 * @file SculptTextureBar.h
 * @brief Bottom of the viewport in Sculpt mode: the texture of the brush in use (BrushTexture.h).
 * Its kind (noise, Voronoi, image, or a material whose shading nodes make the pattern), how it
 * is laid on the terrain and a preview of the mask. "New" writes a material with a Voronoi
 * mixed with a noise and opens it in the shading nodes.
 */

#include "ViewportProjection.h"

#include "Core/Core.h"
#include "Terrain/Brushes/BrushTexture.h"

#include <filesystem>
#include <functional>
#include <string>

namespace Lunex {

	class SculptSession;
	class Texture2D;

	class SculptTextureBar {
	public:
		void Draw(SculptSession& session, const ViewportRect& viewport, bool enabled);
		// Mouse over it or its popups (clicks there are not strokes)
		bool IsOver() const { return m_Over; }

		// Open a material in the shading nodes
		std::function<void(const std::filesystem::path&)> OnEditMaterial;

	private:
		void DrawSettings(Terrain::BrushTexture& texture);
		void DrawSource(Terrain::BrushTexture& texture);
		void UpdatePreview(const Terrain::BrushTexture& texture);

		bool m_Over = false;
		Ref<Texture2D> m_Preview;
		std::string m_PreviewKey;           // settings (and file version) the preview shows
		std::string m_SettingsKey;          // settings of the last look
		double m_PreviewCheck = 0.0;        // last look at the file of an image / material
		std::string m_Problem;
	};

}
