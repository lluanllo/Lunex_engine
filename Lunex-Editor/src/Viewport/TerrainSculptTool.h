#pragma once

/**
 * @file TerrainSculptTool.h
 * @brief The brush of Sculpt mode in the viewport: the circle under the mouse on the terrain and the strokes
 * (Terrain/Brushes/SculptStroke.h does the work). The controls are those of Unreal's landscape: the left button
 * sculpts, Shift does the opposite, Ctrl smooths, [ and ] change the radius and with Shift the strength. Holding F
 * the mouse itself changes the radius (sideways) and the strength (up and down), M switches to the mask and back,
 * X mirrors, Esc drops the stroke.
 *
 * The heights change in place; the undo history takes the whole stroke as one step when the
 * button is released (it compares the scene once the interaction ends).
 */

#include "ViewportProjection.h"

#include "Scene/Entity.h"
#include "Terrain/Brushes/SculptStroke.h"

#include <glm/glm.hpp>

#include <optional>
#include <string>

namespace Lunex {

	class Scene;
	class SculptSession;

	class TerrainSculptTool {
	public:
		// Once a frame in Sculpt mode on a terrain entity. `canStart`: the mouse is over the image
		// and nothing else takes the click
		void Update(Scene& scene, Entity terrain, SculptSession& session, const ViewportProjection& projection, bool canStart);
		bool IsStroking() const { return m_Stroke.IsActive() || m_Sizing; }
		// The mode ended, or it is another terrain: the stroke is over, what it did stays (in its layer too)
		void Finish(Scene* scene, SculptSession& session);

	private:
		struct Frame {
			glm::mat4 World{ 1.0f }, ToLocal{ 1.0f };
		};
		// The mouse's point on the terrain (local space)
		std::optional<glm::vec3> Pick(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection, const glm::vec2& mouse) const;
		void DrawCursor(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection,
			const glm::vec2& center, const Terrain::BrushSettings& settings, bool invert, float opacity) const;
		void DrawLine(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection, const glm::vec2& from, const glm::vec2& to) const;
		void HandleKeys(SculptSession& session);
		// Radius and strength with the mouse while F is held. True while it does
		bool Size(SculptSession& session, const glm::vec2& mouse, float pixelsPerUnit, bool canStart);
		// Screen pixels per unit of height at a local point (Grab follows the mouse with it)
		float PixelsPerUnit(const Frame& frame, const ViewportProjection& projection, const glm::vec3& local) const;

		Terrain::SculptStroke m_Stroke;
		UUID m_On{ 0 };                   // the terrain of the stroke
		glm::vec2 m_Pulled{ 0.0f };       // steady stroke: the brush, on a string behind the mouse
		glm::vec2 m_LastMouse{ 0.0f };
		glm::vec2 m_SizeAt{ 0.0f };       // where the brush stays while it is sized (local XZ)
		bool m_Sizing = false;
		double m_LastDabTime = 0.0;       // airbrush
		std::string m_Said;               // why the last click did nothing, for a while
		double m_SaidUntil = 0.0;
	};

}
