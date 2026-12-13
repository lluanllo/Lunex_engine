#pragma once

/**
 * @file AssetThumbnailProvider.h
 * @brief The picture on each card of the browser: images decoded in the background,
 * materials / meshes / prefabs rendered by a MaterialPreviewRenderer (a budget per frame
 * keeps a folder of 100 meshes from freezing the editor). Other files have none: the card
 * draws the vector icon of their type (AssetFileTypes).
 */

#include "ImageThumbnailLoader.h"
#include "Renderer/Texture.h"
#include "Renderer/MaterialPreviewRenderer.h"

#include <filesystem>
#include <set>
#include <string>
#include <unordered_map>

namespace Lunex {

	class MeshAsset;

	class AssetThumbnailProvider {
	public:
		AssetThumbnailProvider();

		// Prefab meshes are relative to this folder
		void SetAssetRoot(const std::filesystem::path& root) { m_AssetRoot = root; }

		void BeginFrame() { m_RenderBudget = 1; }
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
		Ref<Texture2D> RenderMesh(const std::filesystem::path& path);
		Ref<Texture2D> RenderPrefab(const std::filesystem::path& path);
		Ref<Texture2D> RenderModel(const Ref<MeshAsset>& mesh, const glm::vec4& albedo, float roughness);

		ImageThumbnailLoader m_Images;
		Scope<MaterialPreviewRenderer> m_Preview;
		std::filesystem::path m_AssetRoot;

		std::unordered_map<std::string, Ref<Texture2D>> m_Rendered;   // material, mesh, prefab
		std::set<std::string> m_Failed;
		int m_RenderBudget = 1;
	};

}
