#pragma once

/**
 * @file SelectionTransform.h
 * @brief Moves, rotates and scales the selected entities from where they were when it began
 *
 * Shared by the gizmo and the Blender-style G / R / S transforms. Begin() remembers the world
 * transform of every top-level selected entity; each Apply() recomputes all of them from those
 * (no drift from adding small steps); Cancel() puts them back.
 */

#include "Scene/Components.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex {

	class EntitySelection;

	enum class PivotPoint {
		MedianPoint,       // center of the selected origins
		ActiveElement,     // origin of the active entity
		IndividualOrigins, // each entity rotates / scales around its own origin
		BoundingBox,       // center of the bounds of the selection
	};

	enum class TransformOrientation {
		Global,   // world axes
		Local,    // axes of the active entity (each entity's own with individual origins)
	};

	struct TransformDelta {
		glm::vec3 Translation{ 0.0f };   // world
		glm::mat3 Linear{ 1.0f };        // rotation / scale, in the axes of the orientation
	};

	class SelectionTransform {
	public:
		// Remembers the selection as it is now
		void Begin(const EntitySelection& selection, PivotPoint pivot, TransformOrientation orientation);
		bool IsActive() const { return m_Active; }

		// Sets every entity to its starting transform changed by `delta`
		void Apply(const TransformDelta& delta);
		// Back to the starting transforms
		void Cancel();
		void End() { m_Active = false; m_Items.clear(); }

		// Point the selection rotates / scales around, and the axes of the orientation (world)
		const glm::vec3& GetPivot() const { return m_Pivot; }
		const glm::mat3& GetAxes() const { return m_Axes; }

		// Pivot and axes of a selection without beginning anything (gizmo placement)
		static glm::vec3 ComputePivot(const EntitySelection& selection, PivotPoint pivot);
		static glm::mat3 ComputeAxes(const EntitySelection& selection, TransformOrientation orientation);

	private:
		struct Item {
			Entity Target;
			glm::mat4 World{ 1.0f };
			TransformComponent Local;     // at the start (its angles keep the result continuous)
		};
		std::vector<Item> m_Items;
		glm::vec3 m_Pivot{ 0.0f };
		glm::mat3 m_Axes{ 1.0f };
		bool m_Individual = false;
		bool m_LocalAxes = false;
		bool m_Active = false;
	};

}
