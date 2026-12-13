#pragma once

/**
 * @file ComponentSerializer.h
 * @brief How one component type is written to and read from a scene file.
 *
 * Every serializable component has one entry: the key of its map in the entity's YAML, a
 * writer of the map's contents and a reader that adds (or fills) the component. The scene
 * serializer only walks the ordered list (ComponentSerializers::All); adding a component to
 * the file format means adding one entry, nothing else changes.
 */

#include "Scene/Entity.h"

#include <functional>
#include <string>
#include <vector>

namespace YAML {
	class Emitter;
	class Node;
}

namespace Lunex {

	struct ComponentSerializer {
		std::string Key;                                         // "CameraComponent"
		std::function<bool(Entity)> ShouldWrite;
		std::function<void(YAML::Emitter&, Entity)> Write;       // contents of the component's map
		std::function<void(const YAML::Node&, Entity)> Read;     // the component's map -> entity

		// Written when the entity has a T; write(out, const T&), read(node, entity)
		template<typename T, typename WriteFn, typename ReadFn>
		static ComponentSerializer For(const char* key, WriteFn write, ReadFn read) {
			ComponentSerializer serializer;
			serializer.Key = key;
			serializer.ShouldWrite = [](Entity entity) { return entity.HasComponent<T>(); };
			serializer.Write = [write](YAML::Emitter& out, Entity entity) { write(out, entity.GetComponent<T>()); };
			serializer.Read = read;
			return serializer;
		}
	};

	namespace ComponentSerializers {

		// In file order. Reading follows it too, and some entries rely on earlier ones (the mesh
		// adds the material component, the blueprint is read before the scripts' legacy field)
		const std::vector<ComponentSerializer>& All();

	}

}
