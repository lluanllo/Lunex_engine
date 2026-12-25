#include "stpch.h"
#include "AssetThumbnailProvider.h"
#include "AssetFileTypes.h"

#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Asset/Prefab.h"


namespace Lunex {

	// ------------------------------------------------------------------------
	// Thumbnails
	// ------------------------------------------------------------------------

	AssetThumbnailProvider::AssetThumbnailProvider() {
		m_Preview = CreateScope<MaterialPreviewRenderer>();
		m_Preview->SetResolution(160, 160);
		m_Preview->SetAutoRotate(false);
		m_Preview->SetBackgroundColor(glm::vec4(0.432f, 0.757f, 1.0f, 1.0f));
		m_Preview->SetCameraPosition(glm::vec3(0.0f, -0.3f, 2.5f));
	}

	Ref<Texture2D> AssetThumbnailProvider::Get(const std::filesystem::path& path) {
		const std::string ext = AssetFileTypes::Extension(path);
		if (AssetFileTypes::IsImage(ext) || AssetFileTypes::IsHDR(ext)) {
			return m_Images.Get(path.string());
		}
		if (ext == ".lumat") return GetRendered(path, &AssetThumbnailProvider::RenderMaterial);
		if (ext == ".lumesh") return GetRendered(path, &AssetThumbnailProvider::RenderMesh);
		if (ext == ".luprefab") return GetRendered(path, &AssetThumbnailProvider::RenderPrefab);
		return nullptr;
	}

	Ref<Texture2D> AssetThumbnailProvider::GetRendered(const std::filesystem::path& path, RenderFn render) {
		const std::string key = path.string();
		if (auto it = m_Rendered.find(key); it != m_Rendered.end() && it->second) return it->second;
		if (m_Failed.count(key) || m_RenderBudget <= 0 || !m_Preview) return nullptr;
		m_RenderBudget--;

		Ref<Texture2D> thumbnail;
		try {
			thumbnail = (this->*render)(path);
		}
		catch (...) {}

		if (std::exchange(m_Waiting, false)) return nullptr;   // asked again next frame
		if (!thumbnail) {
			m_Failed.insert(key);
			return nullptr;
		}
		m_Rendered[key] = thumbnail;
		return thumbnail;
	}

	Ref<Texture2D> AssetThumbnailProvider::RenderMaterial(const std::filesystem::path& path) {
		auto material = MaterialRegistry::Get().LoadMaterial(path);
		return material ? m_Preview->GetOrGenerateCachedThumbnail(path, material) : nullptr;
	}

	Ref<Texture2D> AssetThumbnailProvider::MeshPicture(const std::filesystem::path& path, const std::filesystem::path& meshFile, const glm::vec4& albedo, float roughness) {
		if (m_Reading.Mesh) {
			if (!JobSystem::Get().Poll(m_Reading.Pending)) { m_Waiting = true; return nullptr; }
			if (m_Reading.Path != path) {   // of a folder that was left: the next one may start
				m_Reading = {};
				m_Waiting = true;
				return nullptr;
			}
			const Reading read = std::exchange(m_Reading, {});
			read.Mesh->Accept(std::move(*read.Data));
			Ref<Texture2D> picture = RenderModel(read.Mesh, albedo, roughness);
			if (picture) m_Preview->CacheThumbnail(path, picture);
			return picture;
		}

		const Ref<MeshAsset> mesh = MeshAsset::LoadShared(meshFile);
		if (!mesh) return nullptr;
		std::error_code error;
		auto changed = std::filesystem::last_write_time(meshFile, error);
		if (const auto source = std::filesystem::last_write_time(mesh->GetSourcePath(), error); !error) changed = std::max(changed, source);
		if (Ref<Texture2D> kept = m_Preview->LoadCachedThumbnail(path, changed)) return kept;

		if (auto reader = mesh->ReadAhead(); reader && JobSystem::IsInitialized()) {
			m_Reading = { path, mesh, CreateRef<Ref<ModelData>>(), JobSystem::Get().CreateCounter(1) };
			JobSystem::Get().ScheduleIO([data = m_Reading.Data, reader = std::move(reader)] { *data = reader(); }, m_Reading.Pending);
			m_Waiting = true;
			return nullptr;
		}
		// The scene has it
		Ref<Texture2D> picture = RenderModel(mesh, albedo, roughness);
		if (picture) m_Preview->CacheThumbnail(path, picture);
		return picture;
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
			return MeshPicture(path, fullPath, glm::vec4(0.6f, 0.65f, 0.7f, 1.0f), 0.4f);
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
