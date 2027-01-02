#pragma once

/**
 * @file EntityOperations.h
 * @brief What the editor does to entities: duplicate, delete, group, parent, prefabs...
 *
 * One implementation used by every place that offers these operations (hierarchy menus,
 * viewport context menu, shortcuts). Operations act on the shared EntitySelection and leave the
 * result selected, so the user can go on working with it (e.g. moving the duplicates).
 * Undo needs nothing here: the UndoHistory notices the scene changes.
 */

#include "Core/Core.h"
#include "Scene/Entity.h"
#include "Scene/EntityClipboardData.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	class Scene;
	class EntitySelection;
	class MeshAsset;

	class EntityOperations {
	public:
		explicit EntityOperations(EntitySelection& selection) : m_Selection(selection) {}

		void SetContext(const Ref<Scene>& scene) { m_Scene = scene; }
		const Ref<Scene>& GetContext() const { return m_Scene; }
		void SetPrefabsDirectory(const std::filesystem::path& directory) { m_PrefabsDirectory = directory; }

		// ---- Copies (the copies become the selection) ----
		// Independent copies (own material overrides)
		std::vector<Entity> DuplicateSelection();
		// Copies that share the material of the original (editing one edits all)
		std::vector<Entity> InstanceSelection();

		// ---- Clipboard (kept between the scenes of a project) ----
		// The selected entities with everything under them
		void CopyToClipboard();
		void CutToClipboard();
		// New entities (selected), where they were in the world: under the same parent if the
		// scene has it, else at the root
		std::vector<Entity> Paste();
		// The same on a list of the caller. Build: new entities at the root of the scene, one per
		// copy and in their order (null: it could not be made); the selection is left as it is
		std::vector<ClipboardEntity> Copy(const std::vector<Entity>& roots) const;
		std::vector<Entity> Build(const std::vector<ClipboardEntity>& copies, bool renameRoots = false);
		bool CanPaste() const { return !m_Clipboard.empty(); }
		void ClearClipboard() { m_Clipboard.clear(); }

		// ---- Removal ----
		// Children of a deleted entity stay in the scene (moved to its parent)
		void DeleteSelection();
		// Deletes the selected entities and everything under them
		void DeleteSelectionWithChildren();

		// ---- Hierarchy ----
		// Wraps the top-level selected entities in a new group (selected)
		Entity GroupSelection(const std::string& name = "Group");
		void Ungroup(Entity group);
		// Makes every top-level selected entity a child of `parent` (null: root). Keeps world positions
		void ParentSelectionTo(Entity parent);
		void Parent(const std::vector<Entity>& entities, Entity parent);
		Entity CreateChild(Entity parent, const std::string& name = "Child");
		void SelectChildren();
		void SelectAll();

		// ---- Visibility (HiddenComponent) ----
		// While editing: the game still draws them. While playing (a copy that is thrown away): at once.
		// What is hidden in the game already stays so
		void Hide(const std::vector<Entity>& entities);
		// alsoInGame false: what is hidden in the game is left so
		void Show(const std::vector<Entity>& entities, bool alsoInGame);
		void HideSelection();
		// Hides every other root branch but the lights, shows these and their parents
		void Isolate(const std::vector<Entity>& entities);
		bool IsIsolated(const std::vector<Entity>& entities) const;
		// Shows what was hidden only while editing (never what is hidden in the game)
		void ShowAll();
		int CountHiddenWhileEditing() const;

		// ---- Transform ----
		void ResetTransforms(bool translation, bool rotation, bool scale);

		// ---- Assets ----
		// New entity named after the mesh, with its material slots and the physics its import
		// settings ask for (selected)
		Entity CreateMeshEntity(const Ref<MeshAsset>& mesh);
		// A plant or a rock (.lunature), grown already; solid when it has a trunk or stone
		Entity CreateNatureEntity(const std::filesystem::path& path);
		// A child of `host` (with a mesh) that wears the .luhair (selected)
		Entity CreateHairEntity(Entity host, const std::filesystem::path& path);
		// A Gas Domain that takes the .lusim, the floor of its box at `at` (selected)
		Entity CreateSimulationEntity(const std::filesystem::path& path, const glm::vec3& at);
		// The entities that use `mesh` (same asset ID) take it, after a reimport. Returns how many
		uint32_t ReplaceMeshAsset(const Ref<MeshAsset>& mesh);

		// ---- Prefabs ----
		// Saves the entity (and its children) as a .luprefab; returns its path (empty = failed)
		std::filesystem::path CreatePrefab(Entity entity);
		Entity InstantiatePrefab(const std::filesystem::path& path, const glm::vec3& position);

		// Name not used by any entity: "Cube (2)"
		std::string UniqueName(const std::string& name) const;

	private:
		std::vector<Entity> CopySelection(bool shareMaterials);
		void AddModelLights(Entity entity, const Ref<MeshAsset>& mesh);   // children with the file's lights
		void DestroyRecursive(Entity entity);

		EntitySelection& m_Selection;
		Ref<Scene> m_Scene;
		std::filesystem::path m_PrefabsDirectory;
		std::vector<ClipboardEntity> m_Clipboard;   // parents before their children
	};

}
