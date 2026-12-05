#pragma once

/**
 * @file AssetThumbnailProvider.h
 * @brief The picture on each card of the browser: images decoded in the background,
 * materials / meshes / prefabs rendered by a MaterialPreviewRenderer (a budget per frame
 * keeps a folder of 100 meshes from freezing the editor), an icon for everything else.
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

	struct AssetIcons {
		Ref<Texture2D> Folder, File, Back, Forward;
		Ref<Texture2D> Scene, Texture, Shader, Audio, Script, Material, Mesh, Prefab, Skeleton, Animation, Blueprint, Particle;

		void Load();
		// The icon of the file type, File when there is none
		Ref<Texture2D> For(const std::filesystem::path& path) const;
	};

	class AssetThumbnailProvider {
	public:
		AssetThumbnailProvider();

		const AssetIcons& Icons() const { return m_Icons; }

		// Prefab meshes are relative to this folder
		void SetAssetRoot(const std::filesystem::path& root) { m_AssetRoot = root; }

		void BeginFrame() { m_RenderBudget = 1; }
		Ref<Texture2D> Get(const std::filesystem::path& path);

		void Forget(const std::filesystem::path& path);   // deleted or renamed file
		void InvalidateMaterial(const std::filesystem::path& materialPath);
		void InvalidateMaterialDiskCache(const std::filesystem::path& materialPath);
		void Clear();

	private:
		using RenderFn = Ref<Texture2D> (AssetThumbnailProvider::*)(const std::filesystem::path&);

		// Cached, failed-once and budgeted render of an expensive thumbnail
		Ref<Texture2D> GetRendered(const std::filesystem::path& path, const Ref<Texture2D>& fallback, RenderFn render);
		Ref<Texture2D> RenderMaterial(const std::filesystem::path& path);
		Ref<Texture2D> RenderMesh(const std::filesystem::path& path);
		Ref<Texture2D> RenderPrefab(const std::filesystem::path& path);
		Ref<Texture2D> RenderModel(const Ref<MeshAsset>& mesh, const glm::vec4& albedo, float roughness);

		AssetIcons m_Icons;
		ImageThumbnailLoader m_Images;
		Scope<MaterialPreviewRenderer> m_Preview;
		std::filesystem::path m_AssetRoot;

		std::unordered_map<std::string, Ref<Texture2D>> m_Rendered;   // material, mesh, prefab
		std::set<std::string> m_Failed;
		int m_RenderBudget = 1;
	};

}
