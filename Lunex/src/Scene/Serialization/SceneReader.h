#pragma once

/**
 * @file SceneReader.h
 * @brief A scene file read in steps: the text (any thread), what it needs, and its entities, a few at a time.
 *
 * SceneSerializer::Deserialize runs every step at once. SceneLoader spreads them over the frames of the
 * scene that is playing. The World and the shadows are one for the engine: ApplySettings writes them,
 * and only when it is called.
 */

#include "Core/Core.h"

#include <yaml-cpp/yaml.h>

#include <chrono>
#include <filesystem>
#include <unordered_set>
#include <vector>

namespace Lunex {

	class Scene;

	class SceneReader {
	public:
		using TimePoint = std::chrono::steady_clock::time_point;

		explicit SceneReader(std::filesystem::path file) : m_File(std::move(file)) {}

		// Reads the file. Any thread, but the reader belongs to the main one from then on. False (and logged): not a scene
		bool Parse();

		// ---- Main thread, after Parse ----
		// Linked copies of prefabs take the changes of their file, and the models of the entities are listed
		void Prepare();
		const std::vector<std::filesystem::path>& GetModels() const { return m_Models; }
		// Adds entities to the scene until that moment, one at least. True when there are no more
		bool ReadSome(const Ref<Scene>& scene, TimePoint until);
		// The three things above, with the models read in parallel
		void ReadAll(const Ref<Scene>& scene);
		void ApplySettings() const;
		float GetProgress() const { return m_Entities.empty() ? 1.0f : static_cast<float>(m_Next) / static_cast<float>(m_Entities.size()); }

		// One entity of a document. `seen`: the IDs of the others, a repeated one gets a new ID
		static void ReadEntity(const Ref<Scene>& scene, const YAML::Node& node, std::unordered_set<uint64_t>& seen);

	private:
		void Finish(const Ref<Scene>& scene);   // files of older formats

		std::filesystem::path m_File;
		YAML::Node m_Data;
		std::vector<YAML::Node> m_Entities;
		size_t m_Next = 0;
		std::unordered_set<uint64_t> m_Seen;
		std::vector<std::filesystem::path> m_Models;
	};

}
