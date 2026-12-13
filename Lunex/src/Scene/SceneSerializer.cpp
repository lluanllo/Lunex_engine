#include "stpch.h"
#include "SceneSerializer.h"

#include "Entity.h"
#include "Components.h"
#include "Scene/Serialization/ComponentSerializer.h"
#include "Scene/Serialization/SceneSettingsSerializer.h"
#include "Scene/Serialization/YamlFields.h"

#include <fstream>
#include <unordered_set>

namespace Lunex {

	namespace {
		void WriteEntity(YAML::Emitter& out, Entity entity) {
			LNX_ASSERT(entity.HasComponent<IDComponent>());
			out << YAML::BeginMap;
			out << YAML::Key << "Entity" << YAML::Value << entity.GetUUID();
			for (const ComponentSerializer& component : ComponentSerializers::All()) {
				if (!component.ShouldWrite(entity)) continue;
				out << YAML::Key << component.Key << YAML::BeginMap;
				component.Write(out, entity);
				out << YAML::EndMap;
			}
			out << YAML::EndMap;
		}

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

		void ReadEntities(const Ref<Scene>& scene, const YAML::Node& entities) {
			std::unordered_set<uint64_t> seen;
			for (const auto& node : entities) {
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
		}
	}

	SceneSerializer::SceneSerializer(const Ref<Scene>& scene)
		: m_Scene(scene)
	{
	}

	void SceneSerializer::Serialize(const std::string& filepath) {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Scene" << YAML::Value << "Untitled";
		SceneSettingsSerializer::Write(out);

		out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
		m_Scene->m_Registry.view<entt::entity>().each([&](auto id) {
			if (Entity entity{ id, m_Scene.get() }) WriteEntity(out, entity);
		});
		out << YAML::EndSeq;
		out << YAML::EndMap;

		std::ofstream(filepath) << out.c_str();
		LNX_LOG_INFO("Scene serialized to: {0}", filepath);
	}

	void SceneSerializer::SerializeRuntime(const std::string& filepath) {
		LNX_CORE_ASSERT(false, "Binary scenes are not implemented");
	}

	bool SceneSerializer::Deserialize(const std::string& filepath) {
		YAML::Node data;
		try { data = YAML::LoadFile(filepath); }
		catch (const YAML::Exception& e) {
			LNX_LOG_ERROR("Scene '{0}' could not be parsed: {1}", filepath, e.what());
			return false;
		}
		if (!data["Scene"]) return false;

		LNX_LOG_TRACE("Deserializing scene '{0}'", data["Scene"].as<std::string>());
		SceneSettingsSerializer::Read(data);
		ReadEntities(m_Scene, data["Entities"]);
		return true;
	}

	bool SceneSerializer::DeserializeRuntime(const std::string& filepath) {
		LNX_CORE_ASSERT(false, "Binary scenes are not implemented");
		return false;
	}

	std::string SceneSerializer::EntityToText(Entity entity) {
		YAML::Emitter out;
		WriteEntity(out, entity);
		return out.c_str();
	}

	bool SceneSerializer::DeserializeEntities(const Ref<Scene>& scene, const std::string& yaml) {
		try { ReadEntities(scene, YAML::Load(yaml)["Entities"]); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Entities: {0}", e.what()); return false; }
		return true;
	}

	Entity SceneSerializer::DeserializeEntity(const Ref<Scene>& scene, const std::string& text) {
		try {
			YAML::Node list;
			list.push_back(YAML::Load(text));
			const uint64_t id = list[0]["Entity"].as<uint64_t>();
			ReadEntities(scene, list);
			return scene->GetEntityByUUID(UUID(id));
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Entity: {0}", e.what()); }
		return {};
	}

}
