#pragma once

/**
 * @file NatureAsset.h
 * @brief A plant, a rock, a crystal... saved on disk (.lunature): its recipe. Entities show it with a NatureComponent.
 */

#include "Core/Core.h"
#include "Recipe.h"

#include <filesystem>
#include <string>

namespace Lunex::Nature {

	inline constexpr const char* kAssetExtension = ".lunature";

	class NatureAsset {
	public:
		std::string Name;
		std::filesystem::path Path;
		Recipe Of;

		bool Save();
		std::string FileText() const;   // what Save writes
		// The recipe, and back into this same object (undo history)
		std::string ToText() const { return FileText(); }
		void FromText(const std::string& text);
		static Ref<NatureAsset> Load(const std::filesystem::path& path);
		// Cached by path, read again when the file changes
		static Ref<NatureAsset> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_LoadedTime = {}; }

	private:
		std::filesystem::file_time_type m_LoadedTime{};
	};

}
