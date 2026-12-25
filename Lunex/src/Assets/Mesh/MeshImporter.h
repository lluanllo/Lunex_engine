#pragma once

/**
 * @file MeshImporter.h
 * @brief Model files (.fbx, .gltf, .obj...) become mesh assets (.lumesh): a reference to the file
 * and the settings it is loaded with.
 */

#include "MeshAsset.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	struct MeshImportResult {
		bool Success = false;
		std::string ErrorMessage;
		Ref<MeshAsset> Asset;
		std::filesystem::path OutputPath;
		bool Replaced = false;   // an asset was there already: it keeps its ID
	};

	class MeshImporter {
	public:
		static bool IsSupported(const std::filesystem::path& path);
		static std::vector<std::string> GetSupportedExtensions();

		// `sourcePath` as the mesh asset `outputPath` (.lumesh). An asset already there is replaced and
		// keeps its ID, so the scenes that use it get the new import. `read`: the file already read
		// (MeshAsset::Reader with these settings). Main thread only
		static MeshImportResult Import(const std::filesystem::path& sourcePath, const std::filesystem::path& outputPath,
			const MeshImportSettings& settings = MeshImportSettings(), Ref<ModelData> read = nullptr);

		// Next to the model when it is inside the assets folder, in <assets>/Meshes otherwise
		static std::filesystem::path DefaultOutputPath(const std::filesystem::path& sourcePath, const std::filesystem::path& assetDirectory);
	};

}
