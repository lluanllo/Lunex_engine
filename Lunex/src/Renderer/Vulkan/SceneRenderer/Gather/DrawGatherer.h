#pragma once

/**
 * @file DrawGatherer.h
 * @brief The draws of a view: every mesh entity and mesh particle with its material (classic
 * or node graph), frustum culled, split into opaque / transparent lists and shadow casters.
 * What it fills (GatherTargets): the raster lists, the path tracer's items (every mesh, seen or
 * not: rays also find what the camera does not see), or both (raster views lit by traced probes).
 * Path traced views keep the visible meshes, without materials, for the editor overlays.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Assets/Materials/MaterialAsset.h"

#include <entt.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Lunex {
	class Scene;
	class Mesh;
	class MaterialInstance;
	struct ViewFrustum;
	struct DecalDraw;
}

namespace Lunex::VulkanScene {

	struct SceneResources;

	struct GatherTargets {
		bool Raster = true;    // draws with their materials, shadow casters
		bool Traced = false;   // SceneFrameData::Traced, materials as the path tracer reads them
		uint32_t RasterHeight = 0;   // of the image rasterized: chooses the meshes' levels of detail (0 = full meshes)
	};

	class DrawGatherer {
	public:
		DrawGatherer(SceneResources& resources, const VulkanRenderView& view, GatherTargets targets, SceneFrameData& data,
			VulkanSceneRenderer::Statistics& stats);

		void GatherMeshes(Scene& scene, const ViewFrustum& frustum);
		void GatherMesh(Scene& scene, entt::entity entity, const ViewFrustum& frustum);   // one of them (with a transform and a mesh)
		void GatherMeshParticles(Scene& scene, const ViewFrustum& frustum);
		void GatherDecals(Scene& scene, const ViewFrustum& frustum);   // (after the meshes)
		// Fewer state changes: opaque by pipeline then texture set, transparent back to front
		void Sort();

	private:
		void NoteDecalPixels(const DecalDraw& decal) const;
		// Graph material of `asset` (its params in the frame's params), made once a frame when the instance changes nothing
		GraphBinding BindGraph(const Ref<MaterialAsset>& asset, const MaterialInstance* instance, bool skinned);
		GraphBinding MakeGraphBinding(const Ref<MaterialAsset>& asset, const MaterialInstance* instance, bool skinned);
		// Its params in those of the frame, and its images
		void BindGraphInputs(GraphBinding& gb, const Ref<MaterialAsset>& asset, const MaterialInstance* instance);
		// Classic material: index in the materials buffer, its texture set into `set`
		int AddClassicMaterial(const MaterialAsset::MaterialUniformData& u, const Ref<MaterialAsset>& asset, VkDescriptorSet& set);
		// The same for an instance, made once a frame when it changes nothing of its asset
		struct ClassicBinding { int Material = 0; VkDescriptorSet Textures = VK_NULL_HANDLE; std::shared_ptr<const EmissionMap> Emission; };
		ClassicBinding BindClassic(const MaterialInstance& instance);
		// Path tracer: what a classic material with an emission image gives, to choose the triangles sampled as lights
		std::shared_ptr<const EmissionMap> ClassicEmission(const Ref<MaterialAsset>& asset, const MaterialAsset::MaterialUniformData& u) const;
		void AddTraced(const Mesh& mesh, const GPUMesh& g, const DrawItem& d, uint32_t subKey, uint32_t boneCount, const GraphBinding& gb, int material);
		// Opaque or transparent list (with the graph pipeline when there is one)
		void AddRasterDraw(DrawItem d, const GraphBinding& gb, bool countGraphDraw);
		// d: with its material. One that has none after all goes in as the others
		void AddCasterWithHoles(DrawItem d, const GraphBinding& gb);
		bool DrawsClusters(const GPUMesh& mesh) const;
		bool WantsCasters() const;
		// How big the textures of a material are seen on a mesh with these bounds (TextureStreaming)
		void NoteTextures(const Ref<MaterialAsset>& asset, const GPUMesh& g, const DrawItem& d, const glm::vec3& mn, const glm::vec3& mx);

		SceneResources& m_Resources;
		const VulkanRenderView& m_View;
		const GatherTargets m_Targets;
		SceneFrameData& m_Data;
		VulkanSceneRenderer::Statistics& m_Stats;
		VkDescriptorSet m_DefaultSet = VK_NULL_HANDLE;

		// Level of detail of a draw by what it covers on screen
		int8_t LodOf(const DrawItem& d) const;
		bool m_Clusters = false;                                // large meshes go by clusters in this view
		float m_ShownPixelsPerUnit = 0.0f;                      // of the image as it is shown, at distance 1
		float m_PixelsPerUnit = 0.0f, m_LodPixels = 0.0f;   // at distance 1; the error a level may show (0 = none)

		const void* m_LastWind = nullptr;                       // the last record of the wind written, and where
		int m_WindAt = -1;
		const float m_Time;   // the graphs' clock: one for the whole view, or no two draws would have equal params
		std::vector<glm::vec4> m_ParamScratch;
		std::vector<Ref<Texture2D>> m_TexScratch;
		VulkanTexture2D* m_ClassicScratch[7] = {};
		std::unordered_map<int, std::vector<VulkanTexture2D*>> m_ClassicTextures;   // by material index (path tracer)
		std::unordered_set<int> m_ClassicHoles;                                     // material index: its image has alpha
		// Materials shared by content, so that the draws of their entities can be instanced together.
		// Keys are the raw bytes (the map compares them whole)
		std::string m_Key;
		std::unordered_map<std::string, int> m_ClassicIndex;         // GPUMaterial + texture set -> material
		std::unordered_map<std::string, uint32_t> m_GraphOffsets;    // params + pipeline + textures -> ParamsOffset
		std::unordered_map<const MaterialAsset*, GraphBinding> m_GraphBindings[2];   // without overrides: static / skinned
		std::unordered_map<const MaterialAsset*, ClassicBinding> m_ClassicBindings;  // without overrides
	};

}
