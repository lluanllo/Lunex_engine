#include "stpch.h"
#include "Nature/Grown.h"
#include "EntityOperations.h"

#include "Editor/Selection/EntitySelection.h"

#include "Asset/Prefab.h"
#include "Asset/PrefabLinks.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Scene/Components.h"
#include "Scene/Components/HairAsset.h"
#include "Project/Project.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Simulation/SimAsset.h"
#include "Log/Log.h"

#include <glm/gtc/quaternion.hpp>

#include <set>
#include <unordered_set>

namespace Lunex {

	// ============================================================================
	// NAMES
	// ============================================================================

	namespace {
		// "Cube (3)" -> "Cube"
		std::string BaseName(const std::string& name) {
			const size_t open = name.rfind(" (");
			if (open == std::string::npos || name.back() != ')') return name;
			const std::string number = name.substr(open + 2, name.size() - open - 3);
			if (number.empty() || !std::all_of(number.begin(), number.end(), ::isdigit)) return name;
			return name.substr(0, open);
		}
	}

	std::string EntityOperations::UniqueName(const std::string& name) const {
		if (!m_Scene) return name;
		std::unordered_set<std::string> used;
		for (auto e : m_Scene->GetAllEntitiesWith<TagComponent>()) used.insert(Entity{ e, m_Scene.get() }.GetName());
		if (!used.count(name)) return name;
		const std::string base = BaseName(name);
		for (int i = 1;; i++) {
			std::string candidate = base + " (" + std::to_string(i) + ")";
			if (!used.count(candidate)) return candidate;
		}
	}

	// ============================================================================
	// COPIES
	// ============================================================================

	std::vector<Entity> EntityOperations::CopySelection(bool shareMaterials) {
		std::vector<Entity> copies;
		if (!m_Scene || m_Selection.IsEmpty()) return copies;
		const Entity active = m_Selection.GetActive();
		Entity activeCopy;
		for (Entity original : m_Selection.GetTopLevel()) {
			Entity copy = m_Scene->DuplicateEntity(original);
			if (!copy) continue;
			copy.GetComponent<TagComponent>().Tag = UniqueName(original.GetName());
			if (shareMaterials && original.HasComponent<MaterialComponent>() && copy.HasComponent<MaterialComponent>())
				copy.GetComponent<MaterialComponent>().Instance = original.GetComponent<MaterialComponent>().Instance;
			copies.push_back(copy);
			if (original == active) activeCopy = copy;
		}
		// The copies are what the user works on next (move them right away)
		m_Selection.Set(copies);
		if (activeCopy) m_Selection.SetActive(activeCopy);
		return copies;
	}

	std::vector<Entity> EntityOperations::DuplicateSelection() { return CopySelection(false); }
	std::vector<Entity> EntityOperations::InstanceSelection() { return CopySelection(true); }

	// ============================================================================
	// CLIPBOARD
	// ============================================================================

	std::vector<ClipboardEntity> EntityOperations::Copy(const std::vector<Entity>& roots) const {
		std::vector<ClipboardEntity> copies;
		if (!m_Scene) return copies;
		auto add = [&](auto& self, Entity entity, int parent) -> void {
			ClipboardEntity copy;
			copy.ID = static_cast<uint64_t>(entity.GetUUID());
			copy.Parent = parent;
			if (parent < 0)
				if (Entity above = m_Scene->GetParent(entity)) copy.OriginalParent = static_cast<uint64_t>(above.GetUUID());
			copy.World = m_Scene->GetWorldTransform(entity);
			copy.Name = entity.GetName();
			copy.Text = SceneSerializer::EntityToText(entity);
			const int index = static_cast<int>(copies.size());
			copies.push_back(std::move(copy));
			for (Entity child : m_Scene->GetChildren(entity)) self(self, child, index);
		};
		for (Entity root : roots) add(add, root, -1);
		return copies;
	}

	void EntityOperations::CopyToClipboard() {
		if (!m_Scene || m_Selection.IsEmpty()) return;
		m_Clipboard = Copy(m_Selection.GetTopLevel());
		LNX_LOG_INFO("Copied {0} entity(ies)", m_Clipboard.size());
	}

	void EntityOperations::CutToClipboard() {
		if (!m_Scene || m_Selection.IsEmpty()) return;
		CopyToClipboard();
		DeleteSelectionWithChildren();
	}

	std::vector<Entity> EntityOperations::Build(const std::vector<ClipboardEntity>& copies, bool renameRoots) {
		if (!m_Scene) return {};
		const std::vector<ClipboardEntity> sources = WithNewIDs(copies, [] { return static_cast<uint64_t>(UUID()); });
		std::vector<Entity> created(sources.size());
		for (size_t i = 0; i < sources.size(); i++) {
			const ClipboardEntity& source = sources[i];
			// Roots are renamed like duplicates are; asked before the entity is in the scene
			const std::string name = source.Parent < 0 && renameRoots ? UniqueName(source.Name) : source.Name;
			Entity entity = SceneSerializer::DeserializeEntity(m_Scene, source.Text);
			if (!entity) continue;
			created[i] = entity;
			entity.GetComponent<TagComponent>().Tag = name;
			// The hierarchy of the copy, not the one written in the text
			if (entity.HasComponent<RelationshipComponent>()) entity.GetComponent<RelationshipComponent>() = RelationshipComponent{};
		}
		for (size_t i = 0; i < sources.size(); i++) {
			if (!created[i] || sources[i].Parent < 0 || !created[sources[i].Parent]) continue;
			// Written directly: the local transforms of the text are already right
			Entity entity = created[i], parent = created[sources[i].Parent];
			if (!entity.HasComponent<RelationshipComponent>()) entity.AddComponent<RelationshipComponent>();
			if (!parent.HasComponent<RelationshipComponent>()) parent.AddComponent<RelationshipComponent>();
			entity.GetComponent<RelationshipComponent>().SetParent(parent.GetUUID());
			parent.GetComponent<RelationshipComponent>().AddChild(entity.GetUUID());
		}
		return created;
	}

	std::vector<Entity> EntityOperations::Paste() {
		if (!m_Scene || m_Clipboard.empty()) return {};
		const std::vector<Entity> created = Build(m_Clipboard, true);
		std::vector<Entity> roots;
		// Once the trees are built: roots go to their place in the world, their children with them
		for (size_t i = 0; i < created.size(); i++) {
			const ClipboardEntity& source = m_Clipboard[i];
			if (!created[i] || (source.Parent >= 0 && created[source.Parent])) continue;
			roots.push_back(created[i]);
			if (source.Parent >= 0 || !source.OriginalParent) continue;
			m_Scene->SetWorldTransform(created[i], source.World);
			if (Entity parent = m_Scene->GetEntityByUUID(UUID(source.OriginalParent))) m_Scene->SetParent(created[i], parent);
		}
		m_Selection.Set(roots);
		return roots;
	}

	// ============================================================================
	// REMOVAL
	// ============================================================================

	void EntityOperations::DeleteSelection() {
		if (!m_Scene) return;
		const std::vector<Entity> doomed(m_Selection.GetAll().begin(), m_Selection.GetAll().end());
		m_Selection.Clear();
		for (Entity e : doomed) {
			if (!m_Scene->IsEntityValid(e)) continue;
			// Children go to the parent of the deleted entity
			Entity parent = m_Scene->GetParent(e);
			for (Entity child : m_Scene->GetChildren(e)) {
				if (parent) m_Scene->SetParent(child, parent);
				else m_Scene->RemoveParent(child);
			}
			m_Scene->RemoveParent(e);
			m_Scene->DestroyEntity(e);
		}
	}

	void EntityOperations::DestroyRecursive(Entity entity) {
		for (Entity child : m_Scene->GetChildren(entity)) DestroyRecursive(child);
		m_Scene->DestroyEntity(entity);
	}

	void EntityOperations::DeleteSelectionWithChildren() {
		if (!m_Scene) return;
		const std::vector<Entity> roots = m_Selection.GetTopLevel();
		m_Selection.Clear();
		for (Entity e : roots) {
			if (!m_Scene->IsEntityValid(e)) continue;
			m_Scene->RemoveParent(e);
			DestroyRecursive(e);
		}
	}

	// ============================================================================
	// HIERARCHY
	// ============================================================================

	Entity EntityOperations::GroupSelection(const std::string& name) {
		if (!m_Scene || m_Selection.IsEmpty()) return {};
		const std::vector<Entity> roots = m_Selection.GetTopLevel();
		if (roots.empty()) return {};

		// The group stays where its members live if they share a parent
		Entity commonParent = m_Scene->GetParent(roots.front());
		for (Entity e : roots)
			if (m_Scene->GetParent(e) != commonParent) { commonParent = {}; break; }

		Entity group = m_Scene->CreateEntity(UniqueName(name));
		group.AddComponent<GroupComponent>();
		if (commonParent) {
			m_Scene->SetParent(group, commonParent);
			group.GetComponent<TransformComponent>() = TransformComponent();
		}
		for (Entity e : roots) m_Scene->SetParent(e, group);   // keeps world transforms
		m_Selection.Select(group);
		return group;
	}

	void EntityOperations::Ungroup(Entity group) {
		if (!m_Scene || !group || !group.HasComponent<GroupComponent>()) return;
		Entity parent = m_Scene->GetParent(group);
		const std::vector<Entity> children = m_Scene->GetChildren(group);
		m_Selection.Clear();
		for (Entity child : children) {
			if (parent) m_Scene->SetParent(child, parent);
			else m_Scene->RemoveParent(child);
			m_Selection.Add(child);
		}
		m_Scene->RemoveParent(group);
		m_Scene->DestroyEntity(group);
	}

	void EntityOperations::Parent(const std::vector<Entity>& entities, Entity parent) {
		if (!m_Scene) return;
		for (Entity e : entities) {
			if (!e || e == parent) continue;
			if (!parent) { m_Scene->RemoveParent(e); continue; }
			// Dropping a parent onto its own descendant would make a cycle
			if (m_Scene->IsAncestorOf(e, parent)) continue;
			if (m_Scene->GetParent(e) == parent) continue;
			m_Scene->SetParent(e, parent);
		}
	}

	void EntityOperations::ParentSelectionTo(Entity parent) {
		Parent(m_Selection.GetTopLevel(), parent);
	}

	Entity EntityOperations::CreateChild(Entity parent, const std::string& name) {
		if (!m_Scene) return {};
		Entity child = m_Scene->CreateEntity(UniqueName(name));
		if (parent) {
			m_Scene->SetParent(child, parent);
			child.GetComponent<TransformComponent>() = TransformComponent();
		}
		m_Selection.Select(child);
		return child;
	}

	void EntityOperations::SelectChildren() {
		if (!m_Scene) return;
		std::vector<Entity> pending(m_Selection.GetAll().begin(), m_Selection.GetAll().end());
		const Entity active = m_Selection.GetActive();
		while (!pending.empty()) {
			Entity e = pending.back();
			pending.pop_back();
			for (Entity child : m_Scene->GetChildren(e)) {
				if (!m_Selection.Contains(child)) m_Selection.Add(child);
				pending.push_back(child);
			}
		}
		m_Selection.SetActive(active);
	}

	void EntityOperations::SelectAll() {
		if (!m_Scene) return;
		const Entity active = m_Selection.GetActive();
		std::vector<Entity> all;
		for (auto handle : m_Scene->GetAllEntitiesWith<TagComponent>()) all.emplace_back(handle, m_Scene.get());
		m_Selection.Set(all);
		if (active) m_Selection.SetActive(active);
	}

	// ============================================================================
	// VISIBILITY
	// ============================================================================

	namespace {
		bool Running(const Scene& scene) { return scene.GetContext().Mode != SceneMode::Edit; }

		bool HiddenInGame(Entity e) { return e.HasComponent<HiddenComponent>() && e.GetComponent<HiddenComponent>().InGame; }

		bool HiddenOnlyEditing(Entity e) { return e.HasComponent<HiddenComponent>() && !e.GetComponent<HiddenComponent>().InGame; }

		// A lamp or the sun is not in the way of anything: isolating leaves the light as it is
		bool IsLight(Entity e) { return e.HasComponent<LightComponent>() && !e.HasComponent<MeshComponent>(); }

		// The entities and all their parents
		std::set<Entity> Branch(Scene& scene, const std::vector<Entity>& entities) {
			std::set<Entity> branch;
			for (Entity e : entities)
				for (; e && branch.insert(e).second; e = scene.GetParent(e)) {}
			return branch;
		}
	}

	void EntityOperations::Hide(const std::vector<Entity>& entities) {
		if (!m_Scene) return;
		for (Entity e : entities)
			if (!HiddenInGame(e)) m_Scene->SetHidden(e, true, Running(*m_Scene));
	}

	void EntityOperations::HideSelection() { Hide(m_Selection.GetTopLevel()); }

	void EntityOperations::Show(const std::vector<Entity>& entities, bool alsoInGame) {
		if (!m_Scene) return;
		for (Entity e : entities)
			if (alsoInGame || !HiddenInGame(e)) m_Scene->SetHidden(e, false);
	}

	void EntityOperations::Isolate(const std::vector<Entity>& entities) {
		if (!m_Scene || entities.empty()) return;
		const std::set<Entity> branch = Branch(*m_Scene, entities);
		for (Entity e : branch)
			if (HiddenOnlyEditing(e)) m_Scene->SetHidden(e, false);
		std::vector<Entity> others;
		for (auto handle : m_Scene->GetAllEntitiesWith<TagComponent>()) {
			Entity e{ handle, m_Scene.get() };
			if (!m_Scene->GetParent(e) && !branch.count(e) && !IsLight(e)) others.push_back(e);
		}
		Hide(others);
	}

	bool EntityOperations::IsIsolated(const std::vector<Entity>& entities) const {
		if (!m_Scene || entities.empty()) return false;
		const std::set<Entity> branch = Branch(*m_Scene, entities);
		for (Entity e : branch)
			if (e.HasComponent<HiddenComponent>()) return false;
		bool any = false;
		for (auto handle : m_Scene->GetAllEntitiesWith<TagComponent>()) {
			Entity e{ handle, m_Scene.get() };
			if (m_Scene->GetParent(e) || branch.count(e) || IsLight(e)) continue;
			if (!e.HasComponent<HiddenComponent>()) return false;
			any |= HiddenOnlyEditing(e);
		}
		return any;
	}

	void EntityOperations::ShowAll() {
		if (!m_Scene) return;
		std::vector<Entity> hidden;
		for (auto handle : m_Scene->GetAllEntitiesWith<HiddenComponent>()) hidden.emplace_back(handle, m_Scene.get());
		Show(hidden, false);
	}

	int EntityOperations::CountHiddenWhileEditing() const {
		if (!m_Scene) return 0;
		int count = 0;
		for (auto handle : m_Scene->GetAllEntitiesWith<HiddenComponent>())
			count += HiddenOnlyEditing(Entity{ handle, m_Scene.get() });
		return count;
	}

	// ============================================================================
	// TRANSFORM
	// ============================================================================

	void EntityOperations::ResetTransforms(bool translation, bool rotation, bool scale) {
		for (Entity e : m_Selection.GetAll()) {
			if (!e.HasComponent<TransformComponent>()) continue;
			auto& tc = e.GetComponent<TransformComponent>();
			if (translation) tc.Translation = glm::vec3(0.0f);
			if (rotation) tc.Rotation = glm::vec3(0.0f);
			if (scale) tc.Scale = glm::vec3(1.0f);
		}
	}

	// ============================================================================
	// PREFABS
	// ============================================================================

	std::filesystem::path EntityOperations::CreatePrefab(Entity entity) {
		if (!entity) return {};
		std::unordered_map<uint64_t, uint64_t> prefabIDs;
		Ref<Prefab> prefab = Prefab::CreateFromEntity(entity, true, &prefabIDs);
		if (!prefab) { LNX_LOG_ERROR("Could not make a prefab of {0}", entity.GetName()); return {}; }

		std::filesystem::path directory = m_PrefabsDirectory;
		if (directory.empty() && Project::GetActive()) directory = Project::GetActiveAssetDirectory() / "Prefabs";
		if (directory.empty()) return {};
		std::error_code ec;
		std::filesystem::create_directories(directory, ec);

		std::filesystem::path path = directory / (entity.GetName() + ".luprefab");
		for (int i = 2; std::filesystem::exists(path); i++)
			path = directory / (entity.GetName() + " (" + std::to_string(i) + ").luprefab");
		if (!prefab->SaveToFile(path)) { LNX_LOG_ERROR("Could not save the prefab {0}", path.string()); return {}; }
		LNX_LOG_INFO("Prefab created: {0}", path.filename().string());
		// The entity it was made from is a copy of it (one inside another copy stays part of that)
		if (const Entity root = PrefabLinks::RootOf(entity); !root || root == entity) PrefabLinks::Link(entity, path, prefabIDs);
		return path;
	}

	Entity EntityOperations::CreateMeshEntity(const Ref<MeshAsset>& mesh) {
		if (!m_Scene || !mesh) return {};
		Entity entity = m_Scene->CreateEntity(UniqueName(mesh->GetName().empty() ? "Mesh" : mesh->GetName()));
		entity.AddComponent<MeshComponent>().SetMeshAsset(mesh);
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
		// The scale and rotation of the import reach a model with bones through its pose
		if (const Ref<Model> model = mesh->GetModel(); model && model->IsSkinned()) entity.AddComponent<AnimatorComponent>();
		const MeshCollision collision = mesh->GetImportSettings().Collision;
		if (collision != MeshCollision::None) {
			const bool dynamic = collision == MeshCollision::Dynamic;
			entity.AddComponent<Rigidbody3DComponent>().Type = dynamic ? Rigidbody3DComponent::BodyType::Dynamic : Rigidbody3DComponent::BodyType::Static;
			entity.AddComponent<MeshCollider3DComponent>().Type = dynamic ? MeshCollider3DComponent::CollisionType::Convex : MeshCollider3DComponent::CollisionType::Concave;
		}
		if (mesh->GetImportSettings().ImportLights) AddModelLights(entity, mesh);
		m_Selection.Select(entity);
		return entity;
	}

	Entity EntityOperations::CreateNatureEntity(const std::filesystem::path& path) {
		if (!m_Scene) return {};
		bool failed = false;
		const std::string stored = Project::StoredAssetPath(path.generic_string());
		const auto grown = Nature::Garden::Get().Find(stored, 0, true, failed);
		if (!grown) return {};
		Entity entity = m_Scene->CreateEntity(UniqueName(path.stem().string()));
		auto& nature = entity.AddComponent<NatureComponent>();
		nature.Recipe = stored;
		nature.Shown = grown;
		auto& mesh = entity.GetComponent<MeshComponent>();
		mesh.Generated = true;
		mesh.GeneratedMaterials = grown->Materials;
		if (grown->Shown) mesh.MeshModel = grown->Shown;
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
		if (!grown->SolidIndices.empty()) {
			entity.AddComponent<Rigidbody3DComponent>().Type = Rigidbody3DComponent::BodyType::Static;
			entity.AddComponent<MeshCollider3DComponent>().Type = MeshCollider3DComponent::CollisionType::Concave;
		}
		m_Selection.Select(entity);
		return entity;
	}

	Entity EntityOperations::CreateHairEntity(Entity host, const std::filesystem::path& path) {
		if (!m_Scene || !host || !host.HasComponent<MeshComponent>() || !HairAsset::GetOrLoad(path)) return {};
		Entity entity = m_Scene->CreateEntity(UniqueName(path.stem().string()));
		m_Scene->SetParent(entity, host);
		entity.GetComponent<TransformComponent>() = TransformComponent();
		entity.AddComponent<HairComponent>().Asset = Project::StoredAssetPath(path.generic_string());
		m_Selection.Select(entity);
		return entity;
	}

	Entity EntityOperations::CreateSimulationEntity(const std::filesystem::path& path, const glm::vec3& at) {
		if (!m_Scene || !Sim::SimAsset::GetOrLoad(path)) return {};
		Entity entity = m_Scene->CreateEntity(UniqueName(path.stem().string()));
		entity.GetComponent<TransformComponent>().Translation = at;
		entity.AddComponent<GasDomainComponent>().Asset = Project::StoredAssetPath(path);
		m_Selection.Select(entity);
		return entity;
	}

	void EntityOperations::AddModelLights(Entity entity, const Ref<MeshAsset>& mesh) {
		Ref<Model> model = mesh->GetModel();
		if (!model) return;
		uint32_t skipped = 0;
		for (const ModelLight& light : model->GetLights()) {
			if (light.Intensity <= 0.0f) { skipped++; continue; }   // exporters write 0 when they lose the value
			Entity child = m_Scene->CreateEntity(UniqueName(light.Name.empty() ? "Light" : light.Name));
			auto& transform = child.GetComponent<TransformComponent>();
			transform.Translation = light.Position;
			// Lights shine along -Z, like glTF
			transform.Rotation = glm::eulerAngles(glm::quatLookAt(light.Direction, std::abs(light.Direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0)));
			auto& component = child.AddComponent<LightComponent>();
			component.SetType(light.Type == ModelLight::Kind::Directional ? LightType::Directional : light.Type == ModelLight::Kind::Spot ? LightType::Spot : LightType::Point);
			component.SetColor(light.Color);
			component.SetIntensity(light.Intensity);
			if (light.Type == ModelLight::Kind::Spot) component.LightInstance->SetCone(light.InnerConeDegrees, light.OuterConeDegrees);
			m_Scene->SetParent(child, entity);
		}
		if (skipped) LNX_LOG_WARN("{0}: {1} light(s) of the file have no intensity and were not added", mesh->GetName(), skipped);
	}

	uint32_t EntityOperations::ReplaceMeshAsset(const Ref<MeshAsset>& mesh) {
		if (!m_Scene || !mesh) return 0;
		uint32_t replaced = 0;
		for (auto id : m_Scene->GetAllEntitiesWith<MeshComponent>()) {
			Entity entity{ id, m_Scene.get() };
			auto& component = entity.GetComponent<MeshComponent>();
			const bool uses = component.Asset ? component.Asset->GetID() == mesh->GetID() : component.MeshAssetID == mesh->GetID();
			if (!uses) continue;
			component.SetMeshAsset(mesh);
			replaced++;
		}
		return replaced;
	}

	Entity EntityOperations::InstantiatePrefab(const std::filesystem::path& path, const glm::vec3& position) {
		if (!m_Scene || !std::filesystem::exists(path)) return {};
		Ref<Prefab> prefab = Prefab::LoadFromFile(path);
		if (!prefab) { LNX_LOG_ERROR("Could not load the prefab {0}", path.string()); return {}; }
		Entity root = prefab->Instantiate(m_Scene, position, true);
		if (root) m_Selection.Select(root);
		return root;
	}

}
