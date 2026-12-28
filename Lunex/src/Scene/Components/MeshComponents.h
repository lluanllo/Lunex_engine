#pragma once

/**
 * @file MeshComponents.h
 * @brief Meshes and their surfaces: model, material instance, legacy texture maps.
 */

#include "Core/UUID.h"
#include "Renderer/Texture.h"
#include "Resources/Mesh/Model.h"
#include "Resources/Render/MaterialInstance.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Assets/Materials/MaterialImporter.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include <filesystem>
#include <glm/glm.hpp>

namespace Lunex {

	// ========================================
	// MESH COMPONENT - Updated with MeshAsset support
	// ========================================
	// A mesh in pieces that move on their own (DestructionSystem): drawn like a skinned one, with a matrix for each
	struct MeshPieces {
		Ref<Model> Shown;
		std::vector<Ref<MaterialAsset>> Materials;   // by submesh material (null: the entity's)
		glm::mat4 Transform{ 1.0f };                 // in place of the entity's
		std::vector<glm::mat4> Palette;
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };          // of all of them, in the world
		uint64_t Version = 0;                        // changes when one moves
	};

	struct MeshComponent {
		// Runtime model (loaded from primitive or MeshAsset)
		Ref<Model> MeshModel;
		
		// Mesh source type
		ModelType Type = ModelType::Cube;
		
		// ========== NEW: MeshAsset Support ==========
		// Reference to MeshAsset for custom models
		Ref<MeshAsset> Asset;
		UUID MeshAssetID;
		std::string MeshAssetPath;  // Path to .lumesh file
		
		// Legacy: Direct file path (deprecated, use MeshAsset instead)
		std::string FilePath;
		
		// Tint color
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };

		// Imported material assets (auto-generated from model, one per unique material)
		std::vector<Ref<MaterialAsset>> ImportedMaterials;
		
		// Material output directory for auto-generated .lumat files
		std::string MaterialOutputDir;

		// Runtime: MeshModel was generated (geometry nodes) and its submeshes use these materials
		// instead of ImportedMaterials (null = the entity's). Not saved: the generator rebuilds it.
		bool Generated = false;
		std::vector<Ref<MaterialAsset>> GeneratedMaterials;

		// Runtime: the air around a plant, now and one frame ago (one matrix: shaders/shared/nature_wind.glsl). Null: still
		std::shared_ptr<const std::vector<glm::mat4>> Wind;

		// Runtime: drawn instead of MeshModel while it is broken (neither saved nor copied)
		std::shared_ptr<const MeshPieces> Pieces;
		const Ref<Model>& DrawnModel() const { return Pieces ? Pieces->Shown : MeshModel; }

		MeshComponent() {
			CreatePrimitive(ModelType::Cube);
		}
		
		MeshComponent(const MeshComponent& other)
			: MeshModel(other.MeshModel)
			, Type(other.Type)
			, Asset(other.Asset)
			, MeshAssetID(other.MeshAssetID)
			, MeshAssetPath(other.MeshAssetPath)
			, FilePath(other.FilePath)
			, Color(other.Color)
			, ImportedMaterials(other.ImportedMaterials)
			, MaterialOutputDir(other.MaterialOutputDir)
			, Generated(other.Generated)
			, GeneratedMaterials(other.GeneratedMaterials)
		{
		}
		
		MeshComponent(ModelType type)
			: Type(type) {
			CreatePrimitive(type);
		}

		// ========== PRIMITIVE CREATION ==========
		
		void CreatePrimitive(ModelType type) {
			Type = type;
			Asset = nullptr;
			MeshAssetID = UUID(0);
			MeshAssetPath.clear();
			FilePath.clear();
			
			switch (type) {
			case ModelType::Cube:
				MeshModel = Model::CreateCube();
				break;
			case ModelType::Sphere:
				MeshModel = Model::CreateSphere();
				break;
			case ModelType::Plane:
				MeshModel = Model::CreatePlane();
				break;
			case ModelType::Cylinder:
				MeshModel = Model::CreateCylinder();
				break;
			case ModelType::FromFile:
				// Will be loaded from Asset or FilePath
				MeshModel = nullptr;
				break;
			}
		}

		// ========== NEW: MeshAsset API ==========
		
		// Set mesh from a MeshAsset
		// importMaterials: false when the caller puts the materials (a scene that is being loaded)
		void SetMeshAsset(Ref<MeshAsset> meshAsset, bool importMaterials = true) {
			if (!meshAsset) return;
			
			Asset = meshAsset;
			MeshAssetID = meshAsset->GetID();
			MeshAssetPath = meshAsset->GetPath().string();
			Type = ModelType::FromFile;
			FilePath.clear();  // Clear legacy path
			
			// Get the model from the asset
			MeshModel = meshAsset->GetModel();
			
			// Auto-generate materials from model data
			if (importMaterials) AutoImportMaterials();
		}
		
		// Set mesh from a .lumesh file path
		void SetMeshAsset(const std::filesystem::path& assetPath) {
			if (!std::filesystem::exists(assetPath)) {
				LNX_LOG_WARN("MeshComponent::SetMeshAsset - File not found: {0}", assetPath.string());
				return;
			}
			
			// Check if it's a .lumesh file
			if (assetPath.extension() == ".lumesh") {
				Asset = MeshAsset::LoadShared(assetPath);
				if (Asset) {
					MeshAssetID = Asset->GetID();
					MeshAssetPath = assetPath.string();
					Type = ModelType::FromFile;
					FilePath.clear();
					MeshModel = Asset->GetModel();
					
					// Auto-generate materials from model data
					AutoImportMaterials();
				}
			}
			else {
				// Legacy: Direct model file - load directly
				LoadFromFile(assetPath.string());
			}
		}
		
		// Get the current MeshAsset
		Ref<MeshAsset> GetMeshAsset() const {
			return Asset;
		}
		
		// Clear the MeshAsset reference
		void ClearMeshAsset() {
			Asset = nullptr;
			MeshAssetID = UUID(0);
			MeshAssetPath.clear();
			MeshModel = nullptr;
			FilePath.clear();
		}
		
		// Check if using a MeshAsset
		bool HasMeshAsset() const {
			return Asset != nullptr;
		}
		
		// Get mesh metadata (from asset or calculated)
		uint32_t GetVertexCount() const {
			if (Asset) return Asset->GetVertexCount();
			if (!MeshModel) return 0;
			
			uint32_t count = 0;
			for (const auto& mesh : MeshModel->GetMeshes()) {
				count += static_cast<uint32_t>(mesh->GetVertices().size());
			}
			return count;
		}
		
		uint32_t GetTriangleCount() const {
			if (Asset) return Asset->GetTriangleCount();
			if (!MeshModel) return 0;
			
			uint32_t count = 0;
			for (const auto& mesh : MeshModel->GetMeshes()) {
				count += static_cast<uint32_t>(mesh->GetIndices().size()) / 3;
			}
			return count;
		}
		
		uint32_t GetSubmeshCount() const {
			if (Asset) return Asset->GetSubmeshCount();
			return MeshModel ? static_cast<uint32_t>(MeshModel->GetMeshes().size()) : 0;
		}

		// ========== LEGACY: Direct file loading (deprecated) ==========
		// Prefer using SetMeshAsset with a .lumesh file instead
		
		void LoadFromFile(const std::string& path) {
			FilePath = path;
			Type = ModelType::FromFile;
			Asset = nullptr;
			MeshAssetID = UUID(0);
			MeshAssetPath.clear();
			MeshModel = CreateRef<Model>(Project::ResolveAssetPath(path).string());      // (relative to the assets, or absolute)
			
			// Auto-generate materials from model data
			AutoImportMaterials();
		}
		
		// ========== UTILITY ==========
		
		// Reload mesh from source
		void Reload() {
			if (Asset) {
				Asset->ReloadModel();
				MeshModel = Asset->GetModel();
			}
			else if (!FilePath.empty()) {
				MeshModel = CreateRef<Model>(Project::ResolveAssetPath(FilePath).string());
			}
			
			// Re-import materials after reload
			AutoImportMaterials();
		}
		
		// The model of an asset belongs to every entity that uses it. Before writing into it, one of its own
		void OwnModel() {
			if (!Asset || !MeshModel || MeshModel != Asset->GetModel()) return;
			if (Ref<Model> own = Asset->CreateOwnModel()) MeshModel = own;
		}

		// Check if mesh is valid and loaded
		bool IsValid() const {
			return MeshModel != nullptr && !MeshModel->GetMeshes().empty();
		}
		
		// ========== MATERIAL AUTO-IMPORT ==========
		
		// Get the material output directory for auto-generated .lumat files
		std::filesystem::path GetMaterialOutputDirectory() const {
			if (!MaterialOutputDir.empty()) {
				return Project::ResolveAssetPath(MaterialOutputDir);
			}
			
			// Default: create materials directory next to the model file
			std::string sourcePath;
			if (Asset && Asset->HasValidSource()) {
				sourcePath = Asset->GetSourcePath().string();
			} else if (!FilePath.empty()) {
				sourcePath = Project::ResolveAssetPath(FilePath).string();
			}
			
			// Materials/<model>: two models of one folder never share a material by name
			if (!sourcePath.empty()) {
				const std::filesystem::path source(sourcePath);
				return source.parent_path() / "Materials" / source.stem();
			}
			
			// Fallback to assets/Materials
			return "assets/Materials";
		}
		
		// Auto-import materials from model data and generate .lumat files
		void AutoImportMaterials() {
			ImportedMaterials.clear();
			if (!MeshModel || !MeshModel->HasMaterialData()) {
				return;
			}
			// The asset was imported without its materials: the entity's material is used
			if (Asset && !Asset->GetImportSettings().ImportMaterials) {
				return;
			}
			
			std::filesystem::path outputDir = GetMaterialOutputDirectory();
			
			LNX_LOG_INFO("MeshComponent: Auto-importing materials to {0}", outputDir.string());
			
			ImportedMaterials = MaterialImporter::CreateMaterialsFromModel(MeshModel, outputDir);
			
			if (!ImportedMaterials.empty()) {
				LNX_LOG_INFO("MeshComponent: Imported {0} materials from model", ImportedMaterials.size());
			}
		}
		
		// Materials the submeshes of MeshModel index (generated or imported)
		const std::vector<Ref<MaterialAsset>>& SubmeshMaterials() const { return Generated ? GeneratedMaterials : ImportedMaterials; }

		// The MaterialAsset of a submesh
		Ref<MaterialAsset> GetSubmeshMaterial(uint32_t submeshIndex) const {
			const auto& materials = Pieces ? Pieces->Materials : SubmeshMaterials();
			if (materials.empty() || !DrawnModel()) return nullptr;
			const auto& indices = DrawnModel()->GetSubmeshMaterialIndices();
			if (submeshIndex < indices.size() && indices[submeshIndex] < materials.size()) return materials[indices[submeshIndex]];
			return materials[0];   // fallback: first material
		}

		// Check if model has per-submesh materials
		bool HasPerSubmeshMaterials() const {
			return !SubmeshMaterials().empty() && MeshModel && !MeshModel->GetSubmeshMaterialIndices().empty();
		}
		// Whether its submeshes are drawn with materials of their own (null ones: the entity's). A material assigned to
		// the entity goes before the imported ones; the pieces of a broken object always say theirs
		bool DrawsSubmeshMaterials(bool entityHasMaterial) const { return Pieces ? !Pieces->Materials.empty() : HasPerSubmeshMaterials() && !entityHasMaterial; }
	};

	struct MaterialComponent {
		// ========== NUEVA ARQUITECTURA ==========
		// Instancia del material (compartida o con overrides locales)
		Ref<MaterialInstance> Instance;
		
		// UUID del MaterialAsset (para serialización y lookup)
		UUID MaterialAssetID;
		
		// Path del asset (para UI y hot-reload)
		std::string MaterialAssetPath;
		
		// Preview thumbnail (generado por MaterialPreviewRenderer)
		Ref<Texture2D> PreviewThumbnail;
		
		// ========== CONSTRUCTORES ==========
		
		// True while the entity still uses the registry's default material: imported
		// per-submesh materials are used then; an assigned material overrides them all.
		bool IsDefaultMaterial() const {
			return !Instance || !Instance->GetBaseAsset() ||
				Instance->GetBaseAsset() == MaterialRegistry::Get().GetDefaultMaterial();
		}

		MaterialComponent() {
			// Usar material por defecto del registry
			auto defaultMaterial = MaterialRegistry::Get().GetDefaultMaterial();
			Instance = MaterialInstance::Create(defaultMaterial);
			MaterialAssetID = defaultMaterial->GetID();
			MaterialAssetPath = ""; // Material por defecto no tiene path
		}
		
		MaterialComponent(const MaterialComponent& other)
			: MaterialAssetID(other.MaterialAssetID)
			, MaterialAssetPath(other.MaterialAssetPath)
			, PreviewThumbnail(other.PreviewThumbnail)
		{
			// Clone the instance to preserve local overrides
			if (other.Instance) {
				Instance = other.Instance->Clone();
			}
			else {
				// Fallback to default material if source has no instance
				auto defaultMaterial = MaterialRegistry::Get().GetDefaultMaterial();
				Instance = MaterialInstance::Create(defaultMaterial);
			}
		}
		
		MaterialComponent& operator=(const MaterialComponent& other) {
			if (this != &other) {
				MaterialAssetID = other.MaterialAssetID;
				MaterialAssetPath = other.MaterialAssetPath;
				PreviewThumbnail = other.PreviewThumbnail;
				
				if (other.Instance) {
					Instance = other.Instance->Clone();
				}
				else {
					// Fallback to default material if source has no instance
					auto defaultMaterial = MaterialRegistry::Get().GetDefaultMaterial();
					Instance = MaterialInstance::Create(defaultMaterial);
				}
			}
			return *this;
		}
		
		MaterialComponent(Ref<MaterialAsset> asset) {
			Instance = MaterialInstance::Create(asset);
			MaterialAssetID = asset->GetID();
			MaterialAssetPath = asset->GetPath().string();
		}
		
		MaterialComponent(const std::filesystem::path& assetPath) {
			auto asset = MaterialRegistry::Get().LoadMaterial(assetPath);
			if (asset) {
				Instance = MaterialInstance::Create(asset);
				MaterialAssetID = asset->GetID();
				MaterialAssetPath = assetPath.string();
			} else {
				// Fallback a material por defecto
				auto defaultMaterial = MaterialRegistry::Get().GetDefaultMaterial();
				Instance = MaterialInstance::Create(defaultMaterial);
				MaterialAssetID = defaultMaterial->GetID();
				MaterialAssetPath = "";
			}
		}
		
		// ========== API DE MATERIAL ==========
		
		// Cambiar el MaterialAsset base (perderá overrides locales)
		void SetMaterialAsset(Ref<MaterialAsset> asset) {
			if (!asset) return;
			
			Instance->SetBaseAsset(asset);
			MaterialAssetID = asset->GetID();
			MaterialAssetPath = asset->GetPath().string();
		}
		
		void SetMaterialAsset(const std::filesystem::path& assetPath) {
			auto asset = MaterialRegistry::Get().LoadMaterial(assetPath);
			if (asset) {
				SetMaterialAsset(asset);
			}
		}
		
		// Obtener información del material
		std::string GetMaterialName() const {
			return Instance ? Instance->GetName() : "None";
		}
		
		UUID GetAssetID() const {
			return MaterialAssetID;
		}
		
		const std::string& GetAssetPath() const {
			return MaterialAssetPath;
		}
		
		Ref<MaterialAsset> GetBaseAsset() const {
			return Instance ? Instance->GetBaseAsset() : nullptr;
		}
		
		// Verificar si hay overrides locales
		bool HasLocalOverrides() const {
			return Instance ? Instance->HasLocalOverrides() : false;
		}
		
		// Resetear overrides (volver al asset base)
		void ResetOverrides() {
			if (Instance) {
				Instance->ResetOverrides();
			}
		}
		
		// ========== PROPERTIES ACCESSORS (con override support) ==========
		// Nota: `asOverride = true` para modificar solo esta instancia
		//       `asOverride = false` para modificar el asset base (afecta a todos)
		
		void SetAlbedo(const glm::vec4& color, bool asOverride = true) {
			if (Instance) Instance->SetAlbedo(color, asOverride);
		}
		
		glm::vec4 GetAlbedo() const {
			return Instance ? Instance->GetAlbedo() : glm::vec4(1.0f);
		}
		
		void SetMetallic(float metallic, bool asOverride = true) {
			if (Instance) Instance->SetMetallic(metallic, asOverride);
		}
		
		float GetMetallic() const {
			return Instance ? Instance->GetMetallic() : 0.0f;
		}
		
		void SetRoughness(float roughness, bool asOverride = true) {
			if (Instance) Instance->SetRoughness(roughness, asOverride);
		}
		
		float GetRoughness() const {
			return Instance ? Instance->GetRoughness() : 0.5f;
		}
		
		void SetSpecular(float specular, bool asOverride = true) {
			if (Instance) Instance->SetSpecular(specular, asOverride);
		}
		
		float GetSpecular() const {
			return Instance ? Instance->GetSpecular() : 0.5f;
		}
		
		void SetNormalIntensity(float intensity, bool asOverride = true) {
			if (Instance) Instance->SetNormalIntensity(intensity, asOverride);
		}
		
		float GetNormalIntensity() const {
			return Instance ? Instance->GetNormalIntensity() : 1.0f;
		}
		
		void SetEmissionColor(const glm::vec3& color, bool asOverride = true) {
			if (Instance) Instance->SetEmissionColor(color, asOverride);
		}
		
		glm::vec3 GetEmissionColor() const {
			return Instance ? Instance->GetEmissionColor() : glm::vec3(0.0f);
		}
		
		void SetEmissionIntensity(float intensity, bool asOverride = true) {
			if (Instance) Instance->SetEmissionIntensity(intensity, asOverride);
		}
		
		float GetEmissionIntensity() const {
			return Instance ? Instance->GetEmissionIntensity() : 0.0f;
		}
		
		// ========== LEGACY API (para compatibilidad temporal) ==========
		// Deprecated: usar SetAlbedo/GetAlbedo en su lugar
		void SetColor(const glm::vec4& color) { SetAlbedo(color); }
		const glm::vec4 GetColor() const { return GetAlbedo(); }
	};

	// ========================================
	// DEPRECATED: TextureComponent
	// ========================================
	// ?? Este componente está OBSOLETO a partir de la nueva arquitectura de materiales
	// 
	// ANTES (sistema antiguo):
	//   MaterialComponent - propiedades PBR
	//   TextureComponent  - texturas PBR
	//
	// AHORA (sistema nuevo):
	//   MaterialComponent - contiene MaterialInstance que incluye TODO:
	//     - Propiedades PBR (metallic, roughness, etc.)
	//     - Texturas PBR (albedo, normal, metallic, etc.)
	//     - Multipliers y configuración avanzada
	//
	// MIGRACIÓN:
	//   1. Crear o cargar un MaterialAsset (.lumat)
	//   2. Asignar texturas al MaterialAsset
	//   3. Asignar el MaterialAsset al MaterialComponent
	//   4. Eliminar TextureComponent de la entidad
	//
	// Este componente se mantendrá temporalmente para compatibilidad con escenas antiguas,
	// pero será eliminado en una versión futura.
	// ========================================
	struct TextureComponent {
		// PBR Texture Maps
		Ref<Texture2D> AlbedoMap;
		Ref<Texture2D> NormalMap;
		Ref<Texture2D> MetallicMap;
		Ref<Texture2D> RoughnessMap;
		Ref<Texture2D> SpecularMap;
		Ref<Texture2D> EmissionMap;
		Ref<Texture2D> AOMap;

		// Texture paths for serialization
		std::string AlbedoPath;
		std::string NormalPath;
		std::string MetallicPath;
		std::string RoughnessPath;
		std::string SpecularPath;
		std::string EmissionPath;
		std::string AOPath;

		// Texture multipliers/exposure
		float MetallicMultiplier = 1.0f;
		float RoughnessMultiplier = 1.0f;
		float SpecularMultiplier = 1.0f;
		float AOMultiplier = 1.0f;

		TextureComponent() = default;
		TextureComponent(const TextureComponent&) = default;

		// Load texture helpers
		void LoadAlbedo(const std::string& path) {
			AlbedoPath = path;
			AlbedoMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		void LoadNormal(const std::string& path) {
			NormalPath = path;
			NormalMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		void LoadMetallic(const std::string& path) {
			MetallicPath = path;
			MetallicMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		void LoadRoughness(const std::string& path) {
			RoughnessPath = path;
			RoughnessMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		void LoadSpecular(const std::string& path) {
			SpecularPath = path;
			SpecularMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		void LoadEmission(const std::string& path) {
			EmissionPath = path;
			EmissionMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		void LoadAO(const std::string& path) {
			AOPath = path;
			AOMap = Texture2D::Create(Project::ResolveAssetPath(path).string());
		}

		// Check if any texture is loaded
		bool HasAnyTexture() const {
			return AlbedoMap || NormalMap || MetallicMap || 
				   RoughnessMap || SpecularMap || EmissionMap || AOMap;
		}

		bool HasAlbedo() const { return AlbedoMap != nullptr; }
		bool HasNormal() const { return NormalMap != nullptr; }
		bool HasMetallic() const { return MetallicMap != nullptr; }
		bool HasRoughness() const { return RoughnessMap != nullptr; }
		bool HasSpecular() const { return SpecularMap != nullptr; }
		bool HasEmission() const { return EmissionMap != nullptr; }
		bool HasAO() const { return AOMap != nullptr; }
	};

}
