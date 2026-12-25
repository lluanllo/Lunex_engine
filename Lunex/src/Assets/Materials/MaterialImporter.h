#pragma once

/**
 * @file MaterialImporter.h
 * @brief Material importing from various formats
 * 
 * MaterialImporter handles loading external material formats.
 */

#include "MaterialAsset.h"
#include "Core/Core.h"
#include <filesystem>

namespace Lunex {

	// Forward declarations
	class Model;
	struct ModelMaterialData;

	/**
	 * @class MaterialImporter
	 * @brief Imports materials from various file formats
	 */
	class MaterialImporter {
	public:
		/**
		 * @brief Import material from file
		 * @param path Path to material file (.lumat, .mtl, etc.)
		 * @return Loaded MaterialAsset or nullptr on failure
		 */
		static Ref<MaterialAsset> Import(const std::filesystem::path& path);
		
		/**
		 * @brief Import material from OBJ .mtl file
		 */
		static Ref<MaterialAsset> ImportMTL(const std::filesystem::path& path);
		
		/**
		 * @brief Import material from glTF/GLB
		 */
		static Ref<MaterialAsset> ImportGLTF(const std::filesystem::path& path, const std::string& materialName);

		/**
		 * @brief Create a MaterialAsset (a node graph, ImportedMaterialGraph) from a material of a model file
		 * @param matData What the file says about the material
		 * @param outputDir Directory to save the .lumat file (empty = not saved)
		 * @param name Name of the material and its file (empty = the one in the file)
		 */
		static Ref<MaterialAsset> CreateFromModelMaterialData(
			const ModelMaterialData& matData,
			const std::filesystem::path& outputDir = "",
			const std::string& name = "");

		/**
		 * @brief Create all materials from a loaded Model, saving as .lumat files
		 * @param model The loaded model with material data
		 * @param outputDir Directory to save .lumat files (e.g., Assets/Materials/)
		 * @return One MaterialAsset per material of the model (Model::GetMaterialData order)
		 */
		static std::vector<Ref<MaterialAsset>> CreateMaterialsFromModel(
			const Ref<Model>& model,
			const std::filesystem::path& outputDir);

		/**
		 * @brief The materials of CreateMaterialsFromModel (same order and names) from the file alone, for
		 * previews: no .lumat is read or written and nothing is registered. Main thread only
		 */
		static std::vector<Ref<MaterialAsset>> CreatePreviewMaterials(const Ref<Model>& model);
		
		/**
		 * @brief Get list of supported file extensions
		 */
		static std::vector<std::string> GetSupportedExtensions();
		
		/**
		 * @brief Check if file extension is supported
		 */
		static bool IsSupported(const std::filesystem::path& path);
	};

} // namespace Lunex
