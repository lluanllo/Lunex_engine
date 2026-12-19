#pragma once

/**
 * @file WeightPaintTool.h
 * @brief The brush of Weight Paint mode in the viewport. Left drag paints with the tool in use
 * (dabs every Spacing x Radius pixels along the mouse path), Ctrl subtracts, Ctrl+click on a bone
 * makes its group the active one. Gradient: drag a line. Sample: click takes the weight under the
 * mouse, Shift+click the strongest group there. [ and ] change the radius, Shift+[ / ] the strength.
 *
 * The bones are drawn over the mesh, the active group's in its color.
 */

#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class WeightPaintSession;

	class WeightPaintTool {
	public:
		// Once a frame in Weight Paint mode. `canStart`: the mouse is over the image and nothing else takes the click
		void Update(WeightPaintSession& session, const ViewportProjection& projection, bool canStart);
		bool IsStroking() const { return m_Stroking; }
		void Cancel(WeightPaintSession& session);

	private:
		void HandleKeys(WeightPaintSession& session);
		void DrawBones(WeightPaintSession& session, const ViewportProjection& projection) const;
		void DrawCursor(const WeightPaintSession& session, const glm::vec2& mouse, bool invert) const;
		bool DabAt(WeightPaintSession& session, const ViewportProjection& projection, const glm::vec2& pixel, const glm::vec2& motion, bool invert);
		int BoneUnder(WeightPaintSession& session, const ViewportProjection& projection, const glm::vec2& mouse) const;

		bool m_Stroking = false;
		bool m_Gradient = false;
		glm::vec2 m_LastDab{ 0.0f };
		glm::vec2 m_GradientStart{ 0.0f };
	};

}
