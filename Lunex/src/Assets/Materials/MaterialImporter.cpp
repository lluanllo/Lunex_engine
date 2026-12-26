#include "stpch.h"
#include "MaterialImporter.h"
#include "MaterialRegistry.h"
#include "Log/Log.h"
#include "Resources/Mesh/Model.h"
#include "ImportedMaterialGraph.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_set>

namespace Lunex {

	Ref<MaterialAsset> MaterialImporter::Import(const std::filesystem::path& path) {
		if (!std::filesystem::exists(path)) {
			LNX_LOG_ERROR("MaterialImporter: File not found: {0}", path.string());
			return nullptr;
		}
		
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
		
		if (ext == ".lumat") {
			return MaterialAsset::LoadFromFile(path);
		}
		else if (ext == ".mtl") {
			return ImportMTL(path);
		}
		else if (ext == ".gltf" || ext == ".glb") {
			LNX_LOG_WARN("MaterialImporter: GLTF import requires material name parameter");
			return nullptr;
		}
		
		LNX_LOG_ERROR("MaterialImporter: Unsupported format: {0}", ext);
		return nullptr;
	}
	
	Ref<MaterialAsset> MaterialImporter::ImportMTL(const std::filesystem::path& path) {
		LNX_LOG_WARN("MaterialImporter: MTL import not yet fully implemented");
		
		Ref<MaterialAsset> material = CreateRef<MaterialAsset>();
		material->SetName(path.stem().string());
		
		return material;
	}
	
	Ref<MaterialAsset> MaterialImporter::ImportGLTF(const std::filesystem::path& path, const std::string& materialName) {
		LNX_LOG_WARN("MaterialImporter: GLTF import not yet fully implemented for single material");
		
		Ref<MaterialAsset> material = CreateRef<MaterialAsset>();
		material->SetName(materialName);
		
		return material;
	}

	namespace {
		std::string FileName(const std::string& name) {
			std::string safe = name;
			for (char& c : safe)
				if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || c == ' ') c = '_';
			return safe;
		}

		std::string Lower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		// One name per material of the file, also when names repeat or are missing
		std::vector<std::string> MaterialNames(const std::vector<ModelMaterialData>& materials) {
			std::vector<std::string> names;
			std::unordered_set<std::string> usedFiles;
			for (size_t i = 0; i < materials.size(); i++) {
				std::string name = materials[i].Name.empty() ? "Material_" + std::to_string(i) : materials[i].Name;
				if (!usedFiles.insert(Lower(FileName(name))).second) {
					name += "_" + std::to_string(i);
					usedFiles.insert(Lower(FileName(name)));
				}
				names.push_back(std::move(name));
			}
			return names;
		}
	}

	Ref<MaterialAsset> MaterialImporter::CreateFromModelMaterialData(
		const ModelMaterialData& matData,
		const std::filesystem::path& outputDir,
		const std::string& name)
	{
		Ref<MaterialAsset> material = CreateRef<MaterialAsset>(name.empty() ? matData.Name : name);
		// The graph is the material; RebuildGraph bakes the fixed-shader parameters from it
		material->SetNodeGraph(MaterialGraph::CreateFromImport(matData));
		material->SetUseNodeGraph(true);
		for (const std::string& error : material->RebuildGraph())
			LNX_LOG_WARN("Imported material '{0}': {1}", material->GetName(), error);

		if (!outputDir.empty()) {
			std::filesystem::create_directories(outputDir);
			const std::filesystem::path lumatPath = outputDir / (FileName(material->GetName()) + ".lumat");
			material->SaveToFile(lumatPath);
			material->SetPath(lumatPath);
			MaterialRegistry::Get().RegisterMaterial(material);
			LNX_LOG_INFO("Created .lumat material: {0}", lumatPath.string());
		}
		return material;
	}

	std::vector<Ref<MaterialAsset>> MaterialImporter::CreateMaterialsFromModel(
		const Ref<Model>& model,
		const std::filesystem::path& outputDir)
	{
		std::vector<Ref<MaterialAsset>> materials;

		if (!model || !model->HasMaterialData()) {
			LNX_LOG_WARN("MaterialImporter::CreateMaterialsFromModel - No material data in model");
			return materials;
		}

		const auto& materialDataList = model->GetMaterialData();
		const std::vector<std::string> names = MaterialNames(materialDataList);
		for (size_t i = 0; i < materialDataList.size(); i++) {
			const ModelMaterialData& matData = materialDataList[i];
			const std::string& name = names[i];

			// A .lumat already there is kept: it may have been edited since the first import
			const std::filesystem::path existingLumat = outputDir / (FileName(name) + ".lumat");
			if (std::filesystem::exists(existingLumat)) {
				if (auto existing = MaterialAsset::LoadFromFile(existingLumat)) {
					MaterialRegistry::Get().RegisterMaterial(existing);
					materials.push_back(existing);
					LNX_LOG_INFO("Loaded existing material: {0}", existingLumat.string());
					continue;
				}
			}

			materials.push_back(CreateFromModelMaterialData(matData, outputDir, name));
		}

		LNX_LOG_INFO("MaterialImporter: Created {0} materials from model", materials.size());
		return materials;
	}
	
	std::vector<Ref<MaterialAsset>> MaterialImporter::CreatePreviewMaterials(const Ref<Model>& model) {
		std::vector<Ref<MaterialAsset>> materials;
		if (!model) return materials;
		const auto& data = model->GetMaterialData();
		const std::vector<std::string> names = MaterialNames(data);
		// No output folder: nothing is saved or registered
		for (size_t i = 0; i < data.size(); i++) materials.push_back(CreateFromModelMaterialData(data[i], {}, names[i]));
		return materials;
	}

	std::vector<std::string> MaterialImporter::GetSupportedExtensions() {
		return { ".lumat", ".mtl", ".gltf", ".glb" };
	}
	
	bool MaterialImporter::IsSupported(const std::filesystem::path& path) {
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
		
		auto supported = GetSupportedExtensions();
		return std::find(supported.begin(), supported.end(), ext) != supported.end();
	}

} // namespace Lunex
