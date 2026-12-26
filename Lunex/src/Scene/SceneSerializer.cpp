#include "stpch.h"
#include "SceneSerializer.h"

#include "Entity.h"
#include "Components.h"
#include "Math/Math.h"
#include "Scene/Serialization/ComponentSerializer.h"
#include "Scene/Serialization/SceneReader.h"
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

		void ReadEntities(const Ref<Scene>& scene, const YAML::Node& entities) {
			std::unordered_set<uint64_t> seen;
			for (const auto& node : entities) SceneReader::ReadEntity(scene, node, seen);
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
		// In the order they were created, the one a file is read in: saving again gives the same file (a view goes
		// from the last one to the first)
		const auto entities = m_Scene->m_Registry.view<IDComponent>();
		for (auto it = entities.rbegin(); it != entities.rend(); ++it)
			if (Entity entity{ *it, m_Scene.get() }) WriteEntity(out, entity);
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
		SceneReader reader(filepath);
		if (!reader.Parse()) return false;
		reader.ApplySettings();
		reader.ReadAll(m_Scene);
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
