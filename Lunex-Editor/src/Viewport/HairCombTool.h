#pragma once

/**
 * @file HairCombTool.h
 * @brief The brush of Hair Comb mode in the viewport. Left drag: Comb pushes the guides the way the
 * mouse goes; the other tools act while the button is held. Ctrl swaps Lengthen / Shorten and
 * Puff / Flatten, Shift smooths. [ and ] change the radius, Shift+[ / ] the strength, F and the
 * mouse both. C: the Comb tool.
 *
 * The guides are drawn over the mesh.
 */

#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class HairCombSession;

	class HairCombTool {
	public:
		// Once a frame in Hair Comb mode. `canStart`: the mouse is over the image and nothing else takes the click
		void Update(HairCombSession& session, const ViewportProjection& projection, bool canStart);
		bool IsStroking() const { return m_Stroking; }
		void Cancel(HairCombSession& session);

	private:
		void HandleKeys(HairCombSession& session);
		bool Size(HairCombSession& session, const glm::vec2& mouse, bool canStart);
		void Stroke(HairCombSession& session, const ViewportProjection& projection, const glm::vec2& mouse);

		bool m_Stroking = false;
		bool m_Sizing = false;
		float m_Time = 0.0f;               // since the last dab of the tools that act while held
		glm::vec2 m_Last{ 0.0f };          // mouse, where the stroke is
		glm::vec2 m_SizeMouse{ 0.0f };     // mouse, last frame of sizing
		glm::vec2 m_SizeAt{ 0.0f };        // where the circle stays while sizing
	};

}
