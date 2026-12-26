#include "stpch.h"
#include "MeshImporter.h"
#include "Log/Log.h"

#include <algorithm>
#include <cctype>

namespace Lunex {

	std::vector<std::string> MeshImporter::GetSupportedExtensions() {
		return { ".obj", ".fbx", ".gltf", ".glb", ".dae", ".3ds", ".ply", ".stl" };
	}

	bool MeshImporter::IsSupported(const std::filesystem::path& path) {
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const auto supported = GetSupportedExtensions();
		return std::find(supported.begin(), supported.end(), ext) != supported.end();
	}

	MeshImportResult MeshImporter::Import(const std::filesystem::path& sourcePath, const std::filesystem::path& outputPath,
		const MeshImportSettings& settings, Ref<ModelData> read) {
		MeshImportResult result;
		result.OutputPath = outputPath;
		if (!std::filesystem::exists(sourcePath)) {
			result.ErrorMessage = "Source file not found: " + sourcePath.string();
			return result;
		}
		if (!IsSupported(sourcePath)) {
			result.ErrorMessage = "Unsupported file format: " + sourcePath.extension().string();
			return result;
		}

		result.Asset = MeshAsset::Import(sourcePath, settings, std::move(read));
		if (!result.Asset) {
			result.ErrorMessage = "The file has no meshes or could not be read: " + sourcePath.filename().string();
			return result;
		}
		result.Asset->SetName(outputPath.stem().string());

		// Replacing an asset: same ID, so scenes and prefabs that reference it stay valid
		if (std::filesystem::exists(outputPath)) {
			if (Ref<MeshAsset> previous = MeshAsset::LoadFromFile(outputPath)) {
				result.Asset->SetID(previous->GetID());
				result.Replaced = true;
			}
		}

		std::error_code error;
		std::filesystem::create_directories(outputPath.parent_path(), error);
		result.Asset->SetPath(outputPath);
		if (!result.Asset->SaveToFile(outputPath)) {
			result.ErrorMessage = "Could not write " + outputPath.string();
			result.Asset = nullptr;
			return result;
		}
		result.Success = true;
		return result;
	}

	std::filesystem::path MeshImporter::DefaultOutputPath(const std::filesystem::path& sourcePath, const std::filesystem::path& assetDirectory) {
		const std::string name = sourcePath.stem().string() + ".lumesh";
		if (assetDirectory.empty()) return sourcePath.parent_path() / name;
		std::error_code error;
		const std::filesystem::path relative = std::filesystem::relative(sourcePath.parent_path(), assetDirectory, error);
		const bool inside = !error && !relative.empty() && relative.generic_string().rfind("..", 0) != 0;
		return (inside ? sourcePath.parent_path() : assetDirectory / "Meshes") / name;
	}

}
