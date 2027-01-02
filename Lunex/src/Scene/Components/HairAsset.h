#pragma once

/**
 * @file HairAsset.h
 * @brief A hairstyle saved on disk (.luhair), that several models can wear. A HairComponent takes it and fits it to its head.
 * The density, length and hold vertex groups are not in it: they are of one mesh.
 */

#include "Core/Core.h"
#include "Nature/HairFit.h"

#include <filesystem>
#include <string>

namespace Lunex {

	inline constexpr const char* kHairExtension = ".luhair";

	class HairAsset {
	public:
		std::string Name;
		std::filesystem::path Path;
		Nature::HairStyle Style;
		Nature::HairPhysics Physics;
		std::string Material;        // a .lumat instead of the look of the style
		std::string Model;           // .lumesh it was made on; empty: a ball
		Nature::HairHead Head;       // the head it was combed on
		float Meter = 1.0f;          // what a meter was in that mesh

		bool Save();
		std::string FileText() const;   // what Save writes
		// All of it, and back into this same object (undo history)
		std::string ToText() const { return FileText(); }
		void FromText(const std::string& text);
		static Ref<HairAsset> Load(const std::filesystem::path& path);
		// Cached by path, read again when the file changes
		static Ref<HairAsset> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_LoadedTime = {}; }
		// Another one each time it is read or saved
		uint64_t Version() const { return m_Version; }

	private:
		std::filesystem::file_time_type m_LoadedTime{};
		uint64_t m_Version = 0;
	};

}
