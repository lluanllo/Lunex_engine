#pragma once

/**
 * @file CoreComponents.h
 * @brief Identity, name, transform and hierarchy of every entity.
 */

#include "Core/UUID.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif
#include <glm/gtx/quaternion.hpp>
#include <string>
#include <vector>

namespace Lunex {

	struct IDComponent {
		UUID ID;

		IDComponent() = default;
		IDComponent(const IDComponent&) = default;
		// Permite emplace con UUID (evita el static_assert/invoke)
		IDComponent(UUID uuid)
			: ID(uuid) {
		}
	};

	struct TagComponent {
		std::string Tag;

		TagComponent() = default;
		TagComponent(const TagComponent&) = default;
		TagComponent(const std::string& tag)
			: Tag(tag) {
		}
	};

	struct TransformComponent {
		glm::vec3 Translation = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Rotation = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Scale = { 1.0f, 1.0f, 1.0f };

		TransformComponent() = default;
		TransformComponent(const TransformComponent&) = default;
		TransformComponent(const glm::vec3& translation)
			: Translation(translation) {
		}

		glm::mat4 GetTransform() const {
			glm::mat4 rotation = glm::toMat4(glm::quat(Rotation));

			return glm::translate(glm::mat4(1.0f), Translation)
				* rotation
				* glm::scale(glm::mat4(1.0f), Scale);
		}
		
		// Get local transform matrix
		glm::mat4 GetLocalTransform() const {
			return GetTransform();
		}
	};

	// It and its children are not drawn and give no light, in the editor as well. The rest of them goes on
	// (physics, scripts, sounds). InGame false: hidden only while editing (a roof put out of the way), the
	// running game draws it
	struct HiddenComponent {
		bool InGame = true;
	};

	// On every entity of a copy of a prefab that stays linked to its file (Asset/PrefabLinks.h)
	struct PrefabLinkComponent {
		std::string Prefab;                 // path relative to the assets; only on the root of the copy
		std::string Source;                 // the matching entity inside the prefab (text: ID remaps must not touch it)
		std::vector<std::string> Changed;   // what this copy changed: "Component/Field", "Component", "Parent"
		std::string Version;                // root: hash of the file the copy was last synchronised with
		std::vector<std::string> Removed;   // root: sources whose entity was deleted from this copy
	};

	// ========================================================================
	// GROUP (Blender-style collection / folder in the hierarchy)
	// ========================================================================

	/**
	 * @struct GroupComponent
	 * @brief Marks an entity as a folder-like group. Children are regular parented
	 *        entities; the group keeps an identity transform so it never moves them.
	 */
	struct GroupComponent {
		bool Expanded = true;
		GroupComponent() = default;
		GroupComponent(const GroupComponent&) = default;
	};

	// ========================================
	// RELATIONSHIP COMPONENT (Parent-Child Hierarchy)
	// ========================================
	struct RelationshipComponent {
		UUID ParentID = 0;                    // UUID del padre (0 = sin padre, root)
		std::vector<UUID> ChildrenIDs;        // UUIDs de los hijos
		
		RelationshipComponent() = default;
		RelationshipComponent(const RelationshipComponent&) = default;
		
		bool HasParent() const { return ParentID != 0; }
		bool HasChildren() const { return !ChildrenIDs.empty(); }
		size_t GetChildCount() const { return ChildrenIDs.size(); }
		
		void AddChild(UUID childID) {
			// Evitar duplicados
			for (const auto& id : ChildrenIDs) {
				if (id == childID) return;
			}
			ChildrenIDs.push_back(childID);
		}
		
		void RemoveChild(UUID childID) {
			ChildrenIDs.erase(
				std::remove(ChildrenIDs.begin(), ChildrenIDs.end(), childID),
				ChildrenIDs.end()
			);
		}
		
		void ClearChildren() {
			ChildrenIDs.clear();
		}
		
		void SetParent(UUID parentID) {
			ParentID = parentID;
		}
		
		void ClearParent() {
			ParentID = 0;
		}
	};

}
