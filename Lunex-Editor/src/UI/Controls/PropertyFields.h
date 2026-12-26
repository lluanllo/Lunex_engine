#pragma once

/**
 * @file PropertyFields.h
 * @brief Property rows (label on the left, field on the right) for the values the basic
 * ones (UIProperty / UIComponents) do not cover: asset paths, entities, enums, ranges,
 * colours with alpha, texts. Every panel and inspector uses these instead of its own copy.
 */

#include "UIProperty.h"
#include "Scene/Scene.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace Lunex::UI {

	// Asset slot: shows the file name, accepts a drop from the Content Browser with one of
	// `extensions` (".png"...). The path is stored relative to the project assets when it can be
	bool PropertyAssetPath(const char* label, std::string& path, std::initializer_list<const char*> extensions);
	// The popup "PickAsset" of a field of one's own (ImGui::OpenPopup opens it): the files of the project with those extensions
	bool PickAsset(std::initializer_list<const char*> extensions, std::string& path);
	// As the components keep it: relative to the assets of the project when it is in them
	std::string StoredAssetPath(const std::filesystem::path& path);
	// Entity picker: drop from the hierarchy, or choose from the list. `id` is the entity UUID (0 = none)
	bool PropertyEntity(const char* label, Scene* scene, uint64_t& id, const char* none, bool onlyBodies);
	// Min / max pair (kept ordered)
	bool PropertyRange(const char* label, glm::vec2& range, float speed, const char* tooltip);
	// Colour with alpha: picker button
	bool PropertyRGBA(const char* label, glm::vec4& color);
	// Colour with alpha: inline RGBA fields with an alpha bar
	void PropertyColorAlpha(const char* label, glm::vec4& color);
	void PropertyDragVec2(const char* label, glm::vec2& value, float speed);
	void PropertyDragInt(const char* label, int& value, int min, int max);
	bool PropertyText(const char* label, std::string& text, bool multiline = false);

	// Drop-down for an enum whose values are 0..options.size()-1
	template<typename E>
	void PropertyEnum(const char* label, E& value, const std::vector<std::string>& options, const char* tooltip = nullptr) {
		int index = static_cast<int>(value);
		if (PropertyDropdown(label, index, options, tooltip)) value = static_cast<E>(index);
	}

}
