#pragma once

/**
 * @file DrawGatherer.h
 * @brief The draws of a view: every mesh entity and mesh particle with its material (classic
 * or node graph), frustum culled, split into opaque / transparent lists and shadow casters.
 * Path traced views hand every mesh to the path tracer instead (rays also find what the camera
 * does not see) and keep the visible ones for the editor overlays.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Assets/Materials/MaterialAsset.h"

#include <unordered_map>
#include <vector>

namespace Lunex {
	class Scene;
	class Mesh;
	class MaterialInstance;
	struct ViewFrustum;
}

namespace Lunex::VulkanScene {

	struct SceneResources;

	class DrawGatherer {
	public:
		DrawGatherer(SceneResources& resources, const VulkanRenderView& view, bool pathTrace, SceneFrameData& data,
			VulkanSceneRenderer::Statistics& stats);

		void GatherMeshes(Scene& scene, const ViewFrustum& frustum);
		void GatherMeshParticles(Scene& scene, const ViewFrustum& frustum);
		// Fewer state changes: opaque by pipeline then texture set, transparent back to front
		void Sort();

	private:
		// Graph material of `asset` (its params appended to the frame's params)
		GraphBinding BindGraph(const Ref<MaterialAsset>& asset, const MaterialInstance* instance, bool skinned);
		// Classic material: index in the materials buffer, its texture set into `set`
		int AddClassicMaterial(const MaterialAsset::MaterialUniformData& u, const Ref<MaterialAsset>& asset, VkDescriptorSet& set);
		void AddTraced(const Mesh& mesh, const GPUMesh& g, const DrawItem& d, uint32_t subKey, uint32_t boneCount, const GraphBinding& gb, int material);
		// Opaque or transparent list (with the graph pipeline when there is one)
		void AddRasterDraw(DrawItem d, const GraphBinding& gb, bool countGraphDraw);
		bool WantsCasters() const;

		SceneResources& m_Resources;
		const VulkanRenderView& m_View;
		const bool m_PathTrace;
		SceneFrameData& m_Data;
		VulkanSceneRenderer::Statistics& m_Stats;
		VkDescriptorSet m_DefaultSet = VK_NULL_HANDLE;

		std::vector<glm::vec4> m_ParamScratch;
		std::vector<Ref<Texture2D>> m_TexScratch;
		VulkanTexture2D* m_ClassicScratch[7] = {};
		std::unordered_map<int, std::vector<VulkanTexture2D*>> m_ClassicTextures;   // by material index (path tracer)
	};

}
