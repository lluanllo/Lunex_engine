#pragma once

/**
 * @file SceneSerializer.h
 * @brief Scene serialization (YAML format)
 * 
 * SceneSerializer handles scene persistence.
 * Supports versioning for future migrations.
 */

#include "Core/Core.h"
#include "Scene.h"
#include "Entity.h"

#include <vector>

namespace Lunex {
	
	/**
	 * @brief Scene file format version (key "Version")
	 *
	 * 3: a child inherits the position, rotation and scale of its parent. Before it, and in files
	 * without the key, it inherited the position only: those are converted when they are read.
	 */
	constexpr uint32_t SCENE_FORMAT_VERSION = 3;
	
	class SceneSerializer {
	public:
		SceneSerializer(const Ref<Scene>& scene);
		
		// ========== TEXT FORMAT (YAML) ==========
		// False: the file could not be written (what was there is kept)
		bool Serialize(const std::string& filepath);
		bool Deserialize(const std::string& filepath);
		
		// ========== PARTS (undo history, save games) ==========
		static std::string EntityToText(Entity entity);
		// The global settings a scene file stores (World, shadows), as text
		static std::string SettingsToText();
		static void SettingsFromText(const std::string& text);
		// One entity written by EntityToText, added to the scene (its ID is the one in the text)
		static Entity DeserializeEntity(const Ref<Scene>& scene, const std::string& text);
		// `yaml`: a document with an "Entities" list. Global settings are not touched
		static bool DeserializeEntities(const Ref<Scene>& scene, const std::string& yaml);
		// Entities (with their hierarchy) of a file older than version 3: their local transforms change so that
		// each one stays where it was in the world. Returns how many changed
		static size_t ConvertPositionOnlyChildren(Scene& scene, const std::vector<Entity>& entities);

		// ========== BINARY FORMAT (Future) ==========
		void SerializeRuntime(const std::string& filepath);
		bool DeserializeRuntime(const std::string& filepath);
		
		// ========== VERSION INFO ==========
		static uint32_t GetFormatVersion() { return SCENE_FORMAT_VERSION; }
		
	private:
		Ref<Scene> m_Scene;
	};
}