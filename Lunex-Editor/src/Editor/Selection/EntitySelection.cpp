#include "stpch.h"
#include "EntitySelection.h"

#include "Scene/Scene.h"
#include "Resources/Mesh/Model.h"

#include <cfloat>

namespace Lunex {

	void EntitySelection::Select(Entity entity) {
		m_Entities.clear();
		m_Active = {};
		if (entity) Add(entity);
	}

	void EntitySelection::Add(Entity entity) {
		if (!entity) return;
		m_Entities.insert(entity);
		m_Active = entity;
	}

	void EntitySelection::Remove(Entity entity) {
		m_Entities.erase(entity);
		if (m_Active == entity) m_Active = m_Entities.empty() ? Entity{} : *m_Entities.rbegin();
	}

	void EntitySelection::Toggle(Entity entity) {
		if (Contains(entity)) Remove(entity);
		else Add(entity);
	}

	void EntitySelection::SetActive(Entity entity) {
		if (Contains(entity)) m_Active = entity;
	}

	void EntitySelection::Set(const std::vector<Entity>& entities) {
		Clear();
		for (Entity e : entities) Add(e);
	}

	void EntitySelection::Clear() {
		m_Entities.clear();
		m_Active = {};
	}

	void EntitySelection::Click(Entity entity, bool extend, bool toggle) {
		if (!entity) {
			if (!extend && !toggle) Clear();
			return;
		}
		if (toggle) Toggle(entity);
		else if (Contains(entity) && (extend || Count() > 1)) SetActive(entity);
		else if (extend) Add(entity);
		else Select(entity);
	}

	void EntitySelection::Validate() {
		for (auto it = m_Entities.begin(); it != m_Entities.end();) {
			Scene* scene = it->GetScene();
			if (!scene || !scene->IsEntityValid(*it)) it = m_Entities.erase(it);
			else ++it;
		}
		if (m_Active && !Contains(m_Active)) m_Active = m_Entities.empty() ? Entity{} : *m_Entities.rbegin();
	}

	std::vector<Entity> EntitySelection::GetTopLevel() const {
		std::vector<Entity> roots;
		for (Entity e : m_Entities) {
			bool ancestorSelected = false;
			Scene* scene = e.GetScene();
			for (Entity parent = scene ? scene->GetParent(e) : Entity{}; parent; parent = scene->GetParent(parent))
				if (Contains(parent)) { ancestorSelected = true; break; }
			if (!ancestorSelected) roots.push_back(e);
		}
		return roots;
	}

	// ============================================================================
	// PIVOTS
	// ============================================================================

	namespace {
		glm::vec3 WorldPosition(Entity e) {
			Scene* scene = e.GetScene();
			return scene ? glm::vec3(scene->GetWorldTransform(e)[3]) : glm::vec3(0.0f);
		}
	}

	glm::vec3 EntitySelection::MedianPoint() const {
		glm::vec3 sum(0.0f);
		int count = 0;
		for (Entity e : m_Entities) {
			if (!e.HasComponent<TransformComponent>()) continue;
			sum += WorldPosition(e);
			count++;
		}
		return count ? sum / static_cast<float>(count) : glm::vec3(0.0f);
	}

	glm::vec3 EntitySelection::ActivePoint() const {
		Entity active = m_Active;
		if (active && active.HasComponent<TransformComponent>()) return WorldPosition(active);
		return MedianPoint();
	}

	glm::vec3 EntitySelection::BoundingBoxCenter() const {
		glm::vec3 lo(FLT_MAX), hi(-FLT_MAX);
		for (Entity e : m_Entities) {
			if (!e.HasComponent<TransformComponent>()) continue;
			const glm::mat4 world = e.GetScene()->GetWorldTransform(e);
			bool hasBounds = false;
			if (e.HasComponent<MeshComponent>() && e.GetComponent<MeshComponent>().MeshModel) {
				for (const auto& mesh : e.GetComponent<MeshComponent>().MeshModel->GetMeshes()) {
					glm::vec3 a, b;
					Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), a, b);
					lo = glm::min(lo, a);
					hi = glm::max(hi, b);
					hasBounds = true;
				}
			}
			if (!hasBounds) {
				const glm::vec3 p(world[3]);
				lo = glm::min(lo, p);
				hi = glm::max(hi, p);
			}
		}
		return lo.x <= hi.x ? (lo + hi) * 0.5f : glm::vec3(0.0f);
	}

}
