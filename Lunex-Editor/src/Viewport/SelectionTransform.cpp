#include "stpch.h"
#include "SelectionTransform.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

namespace Lunex {

	namespace {
		glm::mat3 RotationOf(const glm::mat4& world) {
			glm::mat3 r(world);
			for (int i = 0; i < 3; i++) {
				const float len = glm::length(r[i]);
				r[i] = len > 1e-8f ? r[i] / len : glm::vec3(i == 0, i == 1, i == 2);
			}
			return r;
		}

		glm::mat4 Translation(const glm::vec3& t) { return glm::translate(glm::mat4(1.0f), t); }
	}

	glm::vec3 SelectionTransform::ComputePivot(const EntitySelection& selection, PivotPoint pivot) {
		switch (pivot) {
			case PivotPoint::ActiveElement: return selection.ActivePoint();
			case PivotPoint::BoundingBox:   return selection.BoundingBoxCenter();
			default:                        return selection.MedianPoint();
		}
	}

	glm::mat3 SelectionTransform::ComputeAxes(const EntitySelection& selection, TransformOrientation orientation) {
		Entity active = selection.GetActive();
		if (orientation != TransformOrientation::Local || !active || !active.HasComponent<TransformComponent>()) return glm::mat3(1.0f);
		return RotationOf(active.GetScene()->GetWorldTransform(active));
	}

	void SelectionTransform::Begin(const EntitySelection& selection, PivotPoint pivot, TransformOrientation orientation) {
		m_Items.clear();
		for (Entity e : selection.GetTopLevel()) {
			if (!e.HasComponent<TransformComponent>()) continue;
			m_Items.push_back({ e, e.GetScene()->GetWorldTransform(e), e.GetComponent<TransformComponent>().Rotation });
		}
		m_Individual = pivot == PivotPoint::IndividualOrigins;
		m_LocalAxes = orientation == TransformOrientation::Local;
		m_Pivot = ComputePivot(selection, m_Individual ? PivotPoint::MedianPoint : pivot);
		m_Axes = ComputeAxes(selection, orientation);
		m_Active = !m_Items.empty();
	}

	void SelectionTransform::Apply(const TransformDelta& delta) {
		if (!m_Active) return;
		for (const Item& item : m_Items) {
			Entity target = item.Target;
			Scene* scene = target.GetScene();
			if (!scene || !scene->IsEntityValid(target)) continue;

			// Each entity in its own axes only with individual origins and local orientation
			const glm::mat3 axes = (m_Individual && m_LocalAxes) ? RotationOf(item.World) : m_Axes;
			const glm::mat3 worldLinear = axes * delta.Linear * glm::transpose(axes);
			const glm::vec3 center = m_Individual ? glm::vec3(item.World[3]) : m_Pivot;
			const glm::mat4 change = Translation(delta.Translation) * Translation(center) * glm::mat4(worldLinear) * Translation(-center);
			scene->SetWorldTransform(target, change * item.World);

			// Same orientation, euler angles closest to where they started (no 360 degree jumps)
			auto& rotation = target.GetComponent<TransformComponent>().Rotation;
			for (int i = 0; i < 3; i++) {
				const float diff = rotation[i] - item.Rotation[i];
				rotation[i] -= glm::two_pi<float>() * std::round(diff / glm::two_pi<float>());
			}
		}
	}

	void SelectionTransform::Cancel() {
		for (const Item& item : m_Items) {
			Entity target = item.Target;
			Scene* scene = target.GetScene();
			if (!scene || !scene->IsEntityValid(target)) continue;
			scene->SetWorldTransform(target, item.World);
			target.GetComponent<TransformComponent>().Rotation = item.Rotation;
		}
		End();
	}

}
