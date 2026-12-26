#pragma once

/**
 * @file EntityClipboardData.h
 * @brief Copied entities as text, and the ID rewriting that makes them new entities (entity
 * copy / paste, prefab instances). No scene here: whoever copies and pastes reads and builds it.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct ClipboardEntity {
		uint64_t ID = 0;
		int Parent = -1;               // index in the list; -1: a root of what was copied
		uint64_t OriginalParent = 0;   // of a root: the parent it had (0: none)
		glm::mat4 World{ 1.0f };
		std::string Name;
		std::string Text;              // SceneSerializer::EntityToText
	};

	// The text of the entity `ownID` with the IDs of `newIDs` replaced: its own, and the
	// references to the others (only IDs long enough not to be confused with another number)
	std::string RemapEntityIDs(std::string text, uint64_t ownID, const std::unordered_map<uint64_t, uint64_t>& newIDs);

	// The same entities as new ones: new IDs, references among them follow. Parents stay first
	std::vector<ClipboardEntity> WithNewIDs(const std::vector<ClipboardEntity>& entities, const std::function<uint64_t()>& newID);

}
