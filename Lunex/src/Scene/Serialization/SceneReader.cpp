#include "stpch.h"
#include "SceneReader.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/SceneSerializer.h"
#include "Asset/PrefabLinks.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/Project.h"
#include "Scene/Serialization/ComponentSerializer.h"
#include "Scene/Serialization/SceneSettingsSerializer.h"

namespace Lunex {

	namespace {
		// A component that fails to read is reported and skipped: the rest of the entity loads
		void ReadComponents(const YAML::Node& node, Entity entity, const std::string& name) {
			for (const ComponentSerializer& component : ComponentSerializers::All()) {
				const YAML::Node data = node[component.Key];
				if (!data) continue;
				try { component.Read(data, entity); }
				catch (const YAML::Exception& e) {
					LNX_LOG_ERROR("Entity '{0}': could not read {1} ({2})", name, component.Key, e.what());
				}
			}
		}
	}

	void SceneReader::ReadEntity(const Ref<Scene>& scene, const YAML::Node& node, std::unordered_set<uint64_t>& seen) {
		uint64_t id = node["Entity"].as<uint64_t>();
		const std::string name = node["TagComponent"] ? node["TagComponent"]["Tag"].as<std::string>() : std::string();

		// A repeated ID (copied by hand, merged files) gets a new one
		if (!seen.insert(id).second) {
			uint64_t fresh;
			do { fresh = static_cast<uint64_t>(UUID()); } while (!seen.insert(fresh).second);
			LNX_LOG_WARN("Duplicate Entity ID {0} ('{1}') detected. Generated new ID {2}.", id, name, fresh);
			id = fresh;
		}
		LNX_LOG_TRACE("Deserialized entity with ID = {0}, name = {1}", id, name);
		ReadComponents(node, scene->CreateEntityWithUUID(id, name), name);
	}

	bool SceneReader::Parse() {
		try {
			m_Data = YAML::LoadFile(m_File.string());
			if (m_Data.IsMap() && m_Data["Scene"]) return true;
			LNX_LOG_ERROR("'{0}' is not a scene", m_File.string());
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Scene '{0}' could not be parsed: {1}", m_File.string(), e.what()); }
		return false;
	}

	void SceneReader::Prepare() {
		// Linked copies of prefabs whose file changed take the changes here
		const YAML::Node entities = PrefabLinks::SyncNodes(m_Data["Entities"]);
		std::unordered_set<std::string> named;
		for (const YAML::Node& entity : entities) {
			m_Entities.push_back(entity);
			const YAML::Node mesh = entity["MeshComponent"];
			if (!mesh || !mesh["MeshAssetPath"]) continue;
			const std::string path = mesh["MeshAssetPath"].as<std::string>(std::string());
			if (!path.empty() && named.insert(path).second) m_Models.push_back(Project::ResolveAssetPath(path));
		}
	}

	bool SceneReader::ReadSome(const Ref<Scene>& scene, TimePoint until) {
		while (m_Next < m_Entities.size()) {
			try { ReadEntity(scene, m_Entities[m_Next], m_Seen); }
			catch (const YAML::Exception& e) { LNX_LOG_ERROR("Scene '{0}': entity {1} could not be read ({2})", m_File.string(), m_Next, e.what()); }
			m_Next++;
			if (m_Next < m_Entities.size() && std::chrono::steady_clock::now() >= until) return false;
		}
		Finish(scene);
		return true;
	}

	void SceneReader::Finish(const Ref<Scene>& scene) {
		const uint32_t version = m_Data["Version"].as<uint32_t>(0);
		if (version > SCENE_FORMAT_VERSION) LNX_LOG_WARN("Scene '{0}' was saved by a newer engine (format {1}, this one reads {2})", m_File.string(), version, SCENE_FORMAT_VERSION);
		if (version >= 3) return;
		std::vector<Entity> entities;
		for (auto id : scene->GetAllEntitiesWith<TransformComponent>()) entities.push_back({ id, scene.get() });
		if (const size_t converted = SceneSerializer::ConvertPositionOnlyChildren(*scene, entities))
			LNX_LOG_INFO("Scene '{0}' is of an older format: {1} children converted to inherit rotation and scale. Save it to keep it that way", m_File.string(), converted);
	}

	void SceneReader::ReadAll(const Ref<Scene>& scene) {
		Prepare();
		// The models, before the entities ask for them one by one (held until they have)
		const auto models = MeshAsset::Preload(m_Models);
		ReadSome(scene, TimePoint::max());
	}

	void SceneReader::ApplySettings() const { SceneSettingsSerializer::Read(m_Data); }

}
