#include "stpch.h"
#include "EntityClipboardData.h"

#include <cctype>

namespace Lunex {

	std::string RemapEntityIDs(std::string text, uint64_t ownID, const std::unordered_map<uint64_t, uint64_t>& newIDs) {
		if (const auto own = newIDs.find(ownID); own != newIDs.end()) {
			const std::string line = "Entity: " + std::to_string(ownID);
			if (const size_t p = text.find(line); p != std::string::npos) text.replace(p, line.size(), "Entity: " + std::to_string(own->second));
		}
		for (const auto& [from, to] : newIDs) {
			if (from < 10000000000ull) continue;   // not a generated ID: could be any other number
			const std::string a = std::to_string(from), b = std::to_string(to);
			for (size_t p = text.find(a); p != std::string::npos; p = text.find(a, p)) {
				const bool digitBefore = p > 0 && std::isdigit(static_cast<unsigned char>(text[p - 1]));
				const bool digitAfter = p + a.size() < text.size() && std::isdigit(static_cast<unsigned char>(text[p + a.size()]));
				if (!digitBefore && !digitAfter) { text.replace(p, a.size(), b); p += b.size(); }
				else p += a.size();
			}
		}
		return text;
	}

	std::vector<ClipboardEntity> WithNewIDs(const std::vector<ClipboardEntity>& entities, const std::function<uint64_t()>& newID) {
		std::unordered_map<uint64_t, uint64_t> ids;
		for (const ClipboardEntity& entity : entities) ids[entity.ID] = newID();
		std::vector<ClipboardEntity> copies = entities;
		for (ClipboardEntity& copy : copies) {
			copy.Text = RemapEntityIDs(std::move(copy.Text), copy.ID, ids);
			copy.ID = ids[copy.ID];
		}
		return copies;
	}

}
