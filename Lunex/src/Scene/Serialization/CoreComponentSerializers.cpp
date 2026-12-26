#include "stpch.h"
#include "ComponentSerializerEntries.h"
#include "YamlFields.h"

#include "Scene/Components.h"

namespace Lunex::ComponentSerializers::Entries {

	// The name is read when the entity is created (SceneSerializer)
	ComponentSerializer Tag() {
		return ComponentSerializer::For<TagComponent>("TagComponent",
			[](YAML::Emitter& out, const TagComponent& c) { out << YAML::Key << "Tag" << YAML::Value << c.Tag; },
			[](const YAML::Node&, Entity) {});
	}

	ComponentSerializer Transform() {
		return ComponentSerializer::For<TransformComponent>("TransformComponent",
			[](YAML::Emitter& out, const TransformComponent& c) {
				out << YAML::Key << "Translation" << YAML::Value << c.Translation;
				out << YAML::Key << "Rotation" << YAML::Value << c.Rotation;
				out << YAML::Key << "Scale" << YAML::Value << c.Scale;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "TransformComponent";
				auto& c = entity.GetComponent<TransformComponent>();   // every entity has one
				YamlFields::Read(node, "Translation", c.Translation, kName);
				YamlFields::Read(node, "Rotation", c.Rotation, kName);
				YamlFields::Read(node, "Scale", c.Scale, kName);
			});
	}

	ComponentSerializer Group() {
		return ComponentSerializer::For<GroupComponent>("GroupComponent",
			[](YAML::Emitter& out, const GroupComponent& c) { out << YAML::Key << "Expanded" << YAML::Value << c.Expanded; },
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddComponent<GroupComponent>();
				YamlFields::Read(node, "Expanded", c.Expanded, "GroupComponent");
			});
	}

	ComponentSerializer Hidden() {
		return ComponentSerializer::For<HiddenComponent>("HiddenComponent",
			[](YAML::Emitter& out, const HiddenComponent& c) {
				out << YAML::Key << "Hidden" << YAML::Value << true;
				out << YAML::Key << "InGame" << YAML::Value << c.InGame;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<HiddenComponent>();
				YamlFields::Read(node, "InGame", c.InGame, "HiddenComponent");   // (absent in older files: everywhere)
			});
	}

	ComponentSerializer PrefabLink() {
		return ComponentSerializer::For<PrefabLinkComponent>("PrefabLinkComponent",
			[](YAML::Emitter& out, const PrefabLinkComponent& c) {
				out << YAML::Key << "Prefab" << YAML::Value << c.Prefab;
				out << YAML::Key << "Source" << YAML::Value << c.Source;
				out << YAML::Key << "Changed" << YAML::Value << c.Changed;
				out << YAML::Key << "Version" << YAML::Value << c.Version;
				out << YAML::Key << "Removed" << YAML::Value << c.Removed;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "PrefabLinkComponent";
				auto& c = entity.AddOrReplaceComponent<PrefabLinkComponent>();
				YamlFields::Read(node, "Prefab", c.Prefab, kName);
				YamlFields::Read(node, "Source", c.Source, kName);
				YamlFields::Read(node, "Changed", c.Changed, kName);
				YamlFields::Read(node, "Version", c.Version, kName);
				YamlFields::Read(node, "Removed", c.Removed, kName);
			});
	}

	// Parent and children by UUID; written only for entities in a hierarchy
	ComponentSerializer Relationship() {
		ComponentSerializer serializer = ComponentSerializer::For<RelationshipComponent>("RelationshipComponent",
			[](YAML::Emitter& out, const RelationshipComponent& c) {
				out << YAML::Key << "ParentID" << YAML::Value << static_cast<uint64_t>(c.ParentID);
				out << YAML::Key << "ChildrenIDs" << YAML::Value << YAML::BeginSeq;
				for (UUID child : c.ChildrenIDs) out << static_cast<uint64_t>(child);
				out << YAML::EndSeq;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddComponent<RelationshipComponent>();
				if (node["ParentID"]) c.ParentID = UUID(node["ParentID"].as<uint64_t>());
				if (auto children = node["ChildrenIDs"]; children && children.IsSequence())
					for (auto child : children) c.ChildrenIDs.push_back(UUID(child.as<uint64_t>()));
			});
		serializer.ShouldWrite = [](Entity entity) {
			if (!entity.HasComponent<RelationshipComponent>()) return false;
			const auto& c = entity.GetComponent<RelationshipComponent>();
			return c.HasParent() || c.HasChildren();
		};
		return serializer;
	}

}
