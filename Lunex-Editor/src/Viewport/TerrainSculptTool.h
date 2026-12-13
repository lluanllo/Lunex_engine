#pragma once

/**
 * @file TerrainSculptTool.h
 * @brief The brush of Sculpt mode in the viewport: the circle under the mouse on the terrain and
 * the strokes. A stroke lays dabs along the mouse path, one every Spacing x Radius; erosion and
 * smoothing also keep working while the mouse holds still (airbrush). Ctrl inverts the brush,
 * Shift smooths. [ and ] change the radius, Shift+[ / ] the strength.
 *
 * The heights change in place; the undo history takes the whole stroke as one step when the
 * button is released (it compares the scene once the interaction ends).
 */

#include "ViewportProjection.h"

#include "Scene/Entity.h"
#include "Terrain/Brushes/TerrainBrush.h"

#include <glm/glm.hpp>

#include <optional>

namespace Lunex {

	class Scene;
	class SculptSession;

	class TerrainSculptTool {
	public:
		// Once a frame in Sculpt mode on a terrain entity. `canStart`: the mouse is over the image
		// and nothing else takes the click
		void Update(Scene& scene, Entity terrain, SculptSession& session, const ViewportProjection& projection, bool canStart);
		bool IsStroking() const { return m_Stroking; }
		void Cancel() { m_Stroking = false; }

	private:
		struct Frame {
			glm::mat4 World{ 1.0f }, ToLocal{ 1.0f };
		};
		// The mouse's point on the terrain (local space)
		std::optional<glm::vec3> Pick(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection, const glm::vec2& mouse) const;
		void DrawCursor(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection,
			const glm::vec3& center, float radius, float strength, bool invert) const;
		void HandleKeys(SculptSession& session);
		// Screen pixels per unit of height at a local point (Grab follows the mouse with it)
		float PixelsPerUnit(const Frame& frame, const ViewportProjection& projection, const glm::vec3& local) const;
		void Dab(Terrain::Heightfield& heights, const Terrain::BrushSettings& settings, const glm::vec2& center, bool invert, float grab);

		bool m_Stroking = false;
		glm::vec2 m_LastDab{ 0.0f };      // local XZ of the last dab
		float m_StrokeHeight = 0.0f;
		float m_LastMouseY = 0.0f;        // Grab
		double m_LastDabTime = 0.0;       // airbrush
		uint32_t m_Seed = 1;
	};

}
