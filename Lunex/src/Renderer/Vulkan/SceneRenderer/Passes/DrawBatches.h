#pragma once

/**
 * @file DrawBatches.h
 * @brief Instancing: which objects of a view each pass draws with one call. Built on the CPU from the
 * gathered draws before the frame is uploaded: the instances, the draw lists that index them and
 * the batches the passes record.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/ShadowLayout.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/LocalShadowCache.h"

#include <vector>

namespace Lunex::VulkanScene {

	// DrawBatch::Lod besides the levels of detail (0..)
	inline constexpr int kLodFull = -1;
	inline constexpr int kLodCoarse = 100;   // shadow casters: the mesh's coarse triangles (ShadowLod)
	inline constexpr int kLodClusters = 101;   // the clusters the GPU chooses (Geometry/ClusterCulling)

	// One vkCmdDrawIndexed: `Count` objects that only differ in their instance
	struct DrawBatch {
		uint32_t Item = 0;            // representative DrawItem of its list (mesh, material)
		uint32_t Count = 0;
		uint32_t FirstInstance = 0;   // into DrawLists::Indices
		int Lod = kLodFull;           // which triangles of the mesh
		int Job = -1;                 // kLodClusters: of ClusterCulling
		int VoxelJob = -1;            // the clusters that are bricks (foliage), with a pipeline of their own
	};

	struct DrawLists {
		std::vector<GPUInstance> Instances;             // one per DrawItem of Draws, Transparent, Casters
		std::vector<uint32_t> Indices;                  // every batch's instances, one after another
		uint32_t FirstCrowd = 0;                        // where the instances of SceneFrameData::Crowds start (not in Instances)
		std::vector<uint32_t> CrowdIndices;             // of each crowd: where its instances are in Indices
		std::vector<DrawBatch> Opaque, Transparent;     // of SceneFrameData::Draws / Transparent
		std::vector<DrawBatch> Sun[kSunCascades];       // of SceneFrameData::Casters
		std::vector<std::vector<DrawBatch>> StaticTiles, MovingTiles;   // of the casters, as LocalShadowWork::Static / Moving

		void Clear() {
			Instances.clear(); Indices.clear(); Opaque.clear(); Transparent.clear(); StaticTiles.clear(); MovingTiles.clear(); CrowdIndices.clear();
			for (auto& cascade : Sun) cascade.clear();
		}
	};

	// Into `lists` (what they had is dropped, their memory is used again). `sun`: null when the sun casts no shadow this frame
	void BuildDrawLists(DrawLists& lists, const SceneFrameData& data, const SunShadowFit* sun, const LocalShadowLayout& layout, const LocalShadowWork& work);

}
