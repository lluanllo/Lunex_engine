#include "stpch.h"
#include "SceneSerializer.h"

#include "Entity.h"
#include "Components.h"
#include "Math/Math.h"
#include "Asset/PrefabLinks.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/Project.h"
#include "Scene/Serialization/ComponentSerializer.h"
#include "Scene/Serialization/SceneSettingsSerializer.h"
#include "Scene/Serialization/YamlFields.h"

#include <glm/gtc/matrix_transform.hpp>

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

	bool SceneSerializer::Serialize(const std::string& filepath) {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Scene" << YAML::Value << "Untitled";
		out << YAML::Key << "Version" << YAML::Value << SCENE_FORMAT_VERSION;
		SceneSettingsSerializer::Write(out);

		out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
		m_Scene->m_Registry.view<entt::entity>().each([&](auto id) {
			if (Entity entity{ id, m_Scene.get() }) WriteEntity(out, entity);
		});
		out << YAML::EndSeq;
		out << YAML::EndMap;

		// Written aside and then moved over: a crash or a full disk must not leave half a scene
		const std::filesystem::path target(filepath);
		std::filesystem::path temporary = target;
		temporary += ".tmp";
		std::error_code error;
		{
			std::ofstream file(temporary);
			file << out.c_str();
			file.flush();
			if (!file) error = std::make_error_code(std::errc::io_error);
		}
		if (!error) std::filesystem::rename(temporary, target, error);
		if (error) {
			LNX_LOG_ERROR("Scene '{0}' could not be written: {1}", filepath, error.message());
			std::filesystem::remove(temporary, error);
			return false;
		}
		LNX_LOG_INFO("Scene serialized to: {0}", filepath);
		return true;
	}

	std::string SceneSerializer::SettingsToText() {
		YAML::Emitter out;
		out << YAML::BeginMap;
		SceneSettingsSerializer::Write(out);
		out << YAML::EndMap;
		return out.c_str();
	}

	void SceneSerializer::SerializeRuntime(const std::string& filepath) {
		LNX_CORE_ASSERT(false, "Binary scenes are not implemented");
	}

	void SceneSerializer::SettingsFromText(const std::string& text) {
		try { SceneSettingsSerializer::Read(YAML::Load(text)); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Scene settings: {0}", e.what()); }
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

		// Linked copies of prefabs whose file changed take the changes here
		const YAML::Node entities = PrefabLinks::SyncNodes(data["Entities"]);

		// The models the entities name, read in parallel before they ask for them one by one (held until they have)
		std::vector<std::filesystem::path> meshes;
		std::unordered_set<std::string> named;
		for (const YAML::Node& entity : entities) {
			const YAML::Node mesh = entity["MeshComponent"];
			if (!mesh || !mesh["MeshAssetPath"]) continue;
			const std::string path = mesh["MeshAssetPath"].as<std::string>(std::string());
			if (!path.empty() && named.insert(path).second) meshes.push_back(Project::ResolveAssetPath(path));
		}
		const auto preloaded = MeshAsset::Preload(meshes);

		ReadEntities(m_Scene, entities);

		const uint32_t version = data["Version"].as<uint32_t>(0);
		if (version > SCENE_FORMAT_VERSION) LNX_LOG_WARN("Scene '{0}' was saved by a newer engine (format {1}, this one reads {2})", filepath, version, SCENE_FORMAT_VERSION);
		if (version < 3) {
			std::vector<Entity> entities;
			for (auto id : m_Scene->m_Registry.view<TransformComponent>()) entities.push_back({ id, m_Scene.get() });
			if (const size_t converted = ConvertPositionOnlyChildren(*m_Scene, entities))
				LNX_LOG_INFO("Scene '{0}' is of an older format: {1} children converted to inherit rotation and scale. Save it to keep it that way", filepath, converted);
		}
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

	size_t SceneSerializer::ConvertPositionOnlyChildren(Scene& scene, const std::vector<Entity>& entities) {
		// The world transform by the old rule: the parent only added its position
		auto oldWorld = [&scene](Entity entity) {
			glm::mat4 world = entity.GetComponent<TransformComponent>().GetTransform();
			for (Entity parent = scene.GetParent(entity); parent && parent.HasComponent<TransformComponent>(); parent = scene.GetParent(parent))
				world[3] += glm::vec4(parent.GetComponent<TransformComponent>().Translation, 0.0f);
			return world;
		};
		struct Change { Entity Child; glm::vec3 Translation, Rotation, Scale; };
		std::vector<Change> changes;
		for (Entity entity : entities) {
			Entity parent = scene.GetParent(entity);
			if (!entity.HasComponent<TransformComponent>() || !parent || !parent.HasComponent<TransformComponent>()) continue;
			const auto& above = parent.GetComponent<TransformComponent>();
			if (above.Rotation == glm::vec3(0.0f) && above.Scale == glm::vec3(1.0f)) continue;
			const glm::mat4 parentWorld = oldWorld(parent);
			if (std::abs(glm::determinant(glm::mat3(parentWorld))) < 1e-12f) continue;
			const auto& local = entity.GetComponent<TransformComponent>();
			// (a mirrored child stays mirrored along the same axes)
			const glm::vec3 sign(local.Scale.x < 0.0f ? -1.0f : 1.0f, local.Scale.y < 0.0f ? -1.0f : 1.0f, local.Scale.z < 0.0f ? -1.0f : 1.0f);
			Change change{ entity };
			if (!Math::DecomposeTransform(glm::scale(glm::inverse(parentWorld) * oldWorld(entity), sign), change.Translation, change.Rotation, change.Scale)) continue;
			change.Scale *= sign;
			changes.push_back(change);
		}
		// All at once: the old transforms of the parents were needed above
		for (const Change& change : changes) {
			auto& transform = Entity(change.Child).GetComponent<TransformComponent>();
			transform.Translation = change.Translation;
			transform.Rotation = change.Rotation;
			transform.Scale = change.Scale;
		}
		return changes.size();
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
