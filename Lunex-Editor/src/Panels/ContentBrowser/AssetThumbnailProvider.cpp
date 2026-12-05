#include "stpch.h"
#include "AssetThumbnailProvider.h"
#include "AssetFileTypes.h"

#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Asset/Prefab.h"
#include "Audio/AudioAsset.h"

namespace Lunex {

	// ------------------------------------------------------------------------
	// Icons
	// ------------------------------------------------------------------------

	void AssetIcons::Load() {
		auto load = [](const char* name) { return Texture2D::Create(std::string("Resources/Icons/ContentBrowser/") + name); };
		Folder = load("FolderIcon.png");
		File = load("FileIcon.png");
		Back = load("BackIcon.png");
		Forward = load("ForwardIcon.png");
		Scene = load("SceneIcon.png");
		Texture = load("ImageIcon.png");
		Shader = load("ShaderIcon.png");
		Audio = load("AudioIcon.png");
		Script = load("ScriptIcon.png");
		Material = load("MaterialIcon.png");
		Mesh = load("MeshIcon.png");
		Prefab = load("PrefabIcon.png");
		Skeleton = load("SkeletonIcon.png");
		Animation = load("AnimationIcon.png");
		Blueprint = load("BlueprintIcon.png");
		Particle = load("ParticleIcon.png");
	}

	Ref<Texture2D> AssetIcons::For(const std::filesystem::path& path) const {
		const std::string ext = AssetFileTypes::Extension(path);
		Ref<Texture2D> icon;
		if (ext == ".lunex") icon = Scene;
		else if (ext == ".lumat") icon = Material;
		else if (ext == ".lumesh") icon = Mesh;
		else if (ext == ".luprefab") icon = Prefab;
		else if (ext == ".luskel") icon = Skeleton;
		else if (ext == ".luanim") icon = Animation;
		else if (ext == ".lublueprint") icon = Blueprint;
		else if (ext == ".luparticle") icon = Particle;
		else if (AssetFileTypes::IsImage(ext) || AssetFileTypes::IsHDR(ext)) icon = Texture;
		else if (ext == ".glsl" || ext == ".shader") icon = Shader;
		else if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) icon = Audio;
		else if (ext == ".cpp" || ext == ".h" || ext == ".cs") icon = Script;
		return icon ? icon : File;
	}

	// ------------------------------------------------------------------------
	// Thumbnails
	// ------------------------------------------------------------------------

	AssetThumbnailProvider::AssetThumbnailProvider() {
		m_Icons.Load();
		m_Preview = CreateScope<MaterialPreviewRenderer>();
		m_Preview->SetResolution(160, 160);
		m_Preview->SetAutoRotate(false);
		m_Preview->SetBackgroundColor(glm::vec4(0.432f, 0.757f, 1.0f, 1.0f));
		m_Preview->SetCameraPosition(glm::vec3(0.0f, -0.3f, 2.5f));
	}

	Ref<Texture2D> AssetThumbnailProvider::Get(const std::filesystem::path& path) {
		const std::string ext = AssetFileTypes::Extension(path);
		if (AssetFileTypes::IsImage(ext) || AssetFileTypes::IsHDR(ext)) {
			if (Ref<Texture2D> image = m_Images.Get(path.string())) return image;
			return m_Icons.For(path);
		}
		if (ext == ".lumat") return GetRendered(path, m_Icons.For(path), &AssetThumbnailProvider::RenderMaterial);
		if (ext == ".lumesh") return GetRendered(path, m_Icons.For(path), &AssetThumbnailProvider::RenderMesh);
		if (ext == ".luprefab") return GetRendered(path, m_Icons.For(path), &AssetThumbnailProvider::RenderPrefab);
		return m_Icons.For(path);
	}

	Ref<Texture2D> AssetThumbnailProvider::GetRendered(const std::filesystem::path& path, const Ref<Texture2D>& fallback, RenderFn render) {
		const std::string key = path.string();
		if (auto it = m_Rendered.find(key); it != m_Rendered.end() && it->second) return it->second;
		if (m_Failed.count(key) || m_RenderBudget <= 0 || !m_Preview) return fallback;
		m_RenderBudget--;

		Ref<Texture2D> thumbnail;
		try {
			thumbnail = (this->*render)(path);
		}
		catch (...) {}

		if (!thumbnail) {
			m_Failed.insert(key);
			return fallback;
		}
		m_Rendered[key] = thumbnail;
		return thumbnail;
	}

	Ref<Texture2D> AssetThumbnailProvider::RenderMaterial(const std::filesystem::path& path) {
		auto material = MaterialRegistry::Get().LoadMaterial(path);
		return material ? m_Preview->GetOrGenerateCachedThumbnail(path, material) : nullptr;
	}

	Ref<Texture2D> AssetThumbnailProvider::RenderMesh(const std::filesystem::path& path) {
		return RenderModel(MeshAsset::LoadFromFile(path), glm::vec4(0.7f, 0.7f, 0.7f, 1.0f), 0.5f);
	}

	Ref<Texture2D> AssetThumbnailProvider::RenderPrefab(const std::filesystem::path& path) {
		auto prefab = Prefab::LoadFromFile(path);
		if (!prefab) return nullptr;
		// The first entity with a mesh stands for the prefab
		for (const auto& entity : prefab->GetEntityData()) {
			const std::string meshPath = PrefabMeshAssetPath(entity);
			if (meshPath.empty()) continue;
			const std::filesystem::path fullPath = m_AssetRoot / meshPath;
			if (!std::filesystem::exists(fullPath)) return nullptr;
			return RenderModel(MeshAsset::LoadFromFile(fullPath), glm::vec4(0.6f, 0.65f, 0.7f, 1.0f), 0.4f);
		}
		return nullptr;
	}

	Ref<Texture2D> AssetThumbnailProvider::RenderModel(const Ref<MeshAsset>& mesh, const glm::vec4& albedo, float roughness) {
		if (!mesh || !mesh->GetModel()) return nullptr;

		// The renderer is shared with the material thumbnails: restore what we change
		const Ref<Model> previousModel = m_Preview->GetPreviewModel();
		const glm::vec4 previousBackground = m_Preview->GetBackgroundColor();

		glm::vec3 boundsMin = mesh->GetBoundsMin();
		glm::vec3 boundsMax = mesh->GetBoundsMax();
		if (glm::length(boundsMax - boundsMin) < 0.001f)   // bounds not stored in the asset
			MaterialPreviewRenderer::ComputeModelBounds(mesh->GetModel(), boundsMin, boundsMax);

		m_Preview->SetPreviewModel(mesh->GetModel());
		m_Preview->FrameBounds(boundsMin, boundsMax);
		m_Preview->SetBackgroundColor(glm::vec4(0.16f, 0.16f, 0.16f, 1.0f));

		auto material = CreateRef<MaterialAsset>("MeshPreview");
		material->SetAlbedo(albedo);
		material->SetMetallic(0.0f);
		material->SetRoughness(roughness);
		Ref<Texture2D> thumbnail = m_Preview->RenderToTexture(material);

		m_Preview->ResetFraming();
		m_Preview->SetBackgroundColor(previousBackground);
		m_Preview->SetPreviewModel(previousModel);
		return thumbnail;
	}

	// ------------------------------------------------------------------------
	// Cache
	// ------------------------------------------------------------------------

	void AssetThumbnailProvider::Forget(const std::filesystem::path& path) {
		m_Images.Forget(path.string());
		m_Rendered.erase(path.string());
		m_Failed.erase(path.string());
	}

	void AssetThumbnailProvider::InvalidateMaterial(const std::filesystem::path& materialPath) {
		m_Rendered.erase(materialPath.string());
		m_Failed.erase(materialPath.string());
	}

	void AssetThumbnailProvider::InvalidateMaterialDiskCache(const std::filesystem::path& materialPath) {
		if (m_Preview) m_Preview->InvalidateCachedThumbnail(materialPath);
	}

	void AssetThumbnailProvider::Clear() {
		m_Images.Clear();
		m_Rendered.clear();
		m_Failed.clear();
	}

}
