#pragma once

/**
 * @file ModalTransform.h
 * @brief Blender-style transforms from the keyboard: G (move), R (rotate), S (scale)
 *
 * While active the mouse drives the transform; X / Y / Z lock it to an axis (again: the local
 * axis, a third time: free), Shift+X / Y / Z to the plane without that axis; typing a number sets
 * the exact amount (units, degrees, factor; '-' flips it); Ctrl inverts snapping.
 * Enter or a left click confirms, Escape or a right click puts everything back.
 */

#include "SelectionTransform.h"
#include "ViewportProjection.h"
#include "ViewportSettings.h"

#include <string>

namespace Lunex {

	class EntitySelection;

	class ModalTransform {
	public:
		enum class Mode { None, Move, Rotate, Scale };

		// Starts on the selection (nothing happens if it is empty)
		void Begin(Mode mode, EntitySelection& selection, const ViewportProjection& projection,
			PivotPoint pivot, TransformOrientation orientation);
		bool IsActive() const { return m_Mode != Mode::None; }
		Mode GetMode() const { return m_Mode; }

		// Every frame while active (inside the viewport window): input, transform, guides
		void Update(const ViewportProjection& projection, const SnapSettings& snap);
		void Cancel();

	private:
		enum class Constraint { None, Axis, Plane };

		void HandleKeys();
		void SetConstraint(int axis, bool plane);
		glm::vec3 AxisWorld(int axis) const;
		TransformDelta ComputeDelta(const ViewportProjection& projection, bool snapping, const SnapSettings& snap);
		void DrawGuides(const ViewportProjection& projection) const;
		void DrawHeader(const ViewportProjection& projection) const;
		bool HasTypedValue() const;
		float TypedValue() const;
		void Confirm();

		Mode m_Mode = Mode::None;
		SelectionTransform m_Transform;
		glm::mat3 m_LocalAxes{ 1.0f };     // axes of the active entity
		glm::vec2 m_StartMouse{ 0.0f };
		glm::vec2 m_PivotScreen{ 0.0f };

		Constraint m_Constraint = Constraint::None;
		int m_Axis = 0;
		bool m_LocalConstraint = false;

		// Rotation: angle around the pivot on screen, unwrapped past +-180
		float m_Angle = 0.0f, m_LastScreenAngle = 0.0f;

		std::string m_Typed;
		std::string m_Header;
	};

}
