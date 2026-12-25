#pragma once

/**
 * @file AssetThumbnailProvider.h
 * @brief The picture on each card of the browser: images decoded in the background,
 * materials / meshes / prefabs rendered by a MaterialPreviewRenderer (a budget per frame
 * keeps a folder of 100 meshes from freezing the editor). A mesh is read in the background,
 * and its picture is kept on disk: a big model is read once, not every time the editor starts. Other files have none: the card
 * draws the vector icon of their type (AssetFileTypes).
 */

#include "ImageThumbnailLoader.h"
#include "Core/JobSystem/JobSystem.h"
#include "Renderer/Texture.h"
#include "Renderer/MaterialPreviewRenderer.h"

#include <filesystem>
#include <set>
#include <string>
#include <unordered_map>

namespace Lunex {

	class MeshAsset;
	struct ModelData;

	class AssetThumbnailProvider {
	public:
		AssetThumbnailProvider();

		// Prefab meshes are relative to this folder
		void SetAssetRoot(const std::filesystem::path& root) { m_AssetRoot = root; }

		// `paused`: nothing is rendered (a project is loading)
		void BeginFrame(bool paused = false) { m_RenderBudget = paused ? 0 : 1; }
		// Null while it is not ready, or when the file has no picture
		Ref<Texture2D> Get(const std::filesystem::path& path);

		void Forget(const std::filesystem::path& path);   // deleted or renamed file
		void InvalidateMaterial(const std::filesystem::path& materialPath);
		void InvalidateMaterialDiskCache(const std::filesystem::path& materialPath);
		void Clear();

	private:
		using RenderFn = Ref<Texture2D> (AssetThumbnailProvider::*)(const std::filesystem::path&);

		// Cached, failed-once and budgeted render of an expensive thumbnail
		Ref<Texture2D> GetRendered(const std::filesystem::path& path, RenderFn render);
		Ref<Texture2D> RenderMaterial(const std::filesystem::path& path);
		Ref<Texture2D> RenderMesh(const std::filesystem::path& path) { return MeshPicture(path, path, glm::vec4(0.7f, 0.7f, 0.7f, 1.0f), 0.5f); }
		// Picture of `mesh` for the file `path`. Null with m_Waiting while the model is being read
		Ref<Texture2D> MeshPicture(const std::filesystem::path& path, const std::filesystem::path& mesh, const glm::vec4& albedo, float roughness);
		Ref<Texture2D> RenderPrefab(const std::filesystem::path& path);
		Ref<Texture2D> RenderModel(const Ref<MeshAsset>& mesh, const glm::vec4& albedo, float roughness);

		ImageThumbnailLoader m_Images;
		Scope<MaterialPreviewRenderer> m_Preview;
		std::filesystem::path m_AssetRoot;

		std::unordered_map<std::string, Ref<Texture2D>> m_Rendered;   // material, mesh, prefab
		std::set<std::string> m_Failed;
		// One model at a time
		struct Reading { std::filesystem::path Path; Ref<MeshAsset> Mesh; Ref<Ref<ModelData>> Data; Ref<JobCounter> Pending; };
		Reading m_Reading;
		bool m_Waiting = false;
		int m_RenderBudget = 1;
	};

}
