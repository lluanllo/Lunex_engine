#pragma once

/**
 * @file ClusterCulling.h
 * @brief Draws meshes made of clusters (Renderer/Lod/MeshClusters.h): the GPU chooses, for the camera and for each
 * shadow map drawn this frame, the clusters it sees and at which detail, and writes their draws. The passes then draw
 * a batch of such a mesh with one indirect call and the pipeline of its material.
 *
 * The camera goes twice (GBuffer pass): first what was not hidden in the last frame; with its depths, a pyramid that
 * tells what else is not hidden in this one. Nothing seen is ever left out.
 */

#include "Renderer/Lod/MeshClusters.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/LocalShadowCache.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex::VulkanScene {

	struct PassContext;
	struct DrawBatch;
	struct DrawItem;
	struct GPUMesh;
	struct DrawLists;
	struct SceneFrameData;
	struct SunShadowFit;
	struct LocalShadowLayout;

	// The farthest depths of a view, in squares of 2, 4, 8... texels (raster/geometry/depth_pyramid.comp)
	struct DepthPyramid {
		static constexpr int kMaxLevels = 16;
		Buffer Data;
		glm::ivec2 Size{ 0 };              // of its first level
		int Levels = 0;
		uint32_t Offsets[kMaxLevels]{};
		uint32_t Width = 0, Height = 0;    // of the image it was made of
		bool Valid = false;
		glm::mat4 View{ 1.0f }, Proj{ 1.0f };   // what that image was seen with
	};

	class ClusterCulling {
	public:
		// Whether meshes can be drawn by clusters at all (device, shaders)
		bool IsAvailable();

		// After BuildDrawLists: a job for each batch of clusters (DrawBatch::Job) and what the GPU needs of it.
		// `camera`: what the view sees the meshes with
		void Plan(PassContext& pc, DrawLists& lists, const ClusterView& camera, const SunShadowFit* sun, const LocalShadowLayout& layout, const LocalShadowWork& work);
		bool HasWork() const { return !m_Jobs.empty(); }
		bool HasCameraWork() const { return m_CameraJobs > 0; }

		// Outside a render pass, before the shadow maps: every view, the camera against the last frame's depths
		void Cull(PassContext& pc);
		// Outside a render pass, once the first ones are in the depth image: what was hidden in the last frame and is not now
		void CullAgain(PassContext& pc);
		// After both: how many there were, for the statistics
		void Finish(PassContext& pc);
		// Into `pc.Stats`, those of the last use of this frame's slot
		static void ReadStatistics(PassContext& pc);

		// The draws of a job. Its mesh's vertices are bound here, the pipeline and the frame set by the pass
		void Draw(VkCommandBuffer cmd, const GPUMesh& mesh, int job, bool again) const;
		// A constant of the pipelines of bricks: where those of the mesh are (raster/voxel/voxel.vert). `push` has the rest
		static void PushVoxels(const PassContext& pc, const GPUMesh& mesh, PushData push);
		// For the view that colors them (raster/editor/clusters.vert)
		VkDeviceAddress CommandsOf(int job, bool again) const;

	private:
		// = cluster_cull.comp
		struct Job { VkDeviceAddress Clusters = 0; uint32_t First = 0, Capacity = 0, FirstAgain = 0, View = 0, Pad[2] = {}; };
		struct View { glm::vec4 Planes[ClusterView::kMostPlanes]; glm::vec4 Eye; glm::ivec4 Info; };
		struct Chunk { uint32_t Slot, First, Count, Job; };
		struct Look { glm::mat4 View, Proj; glm::ivec4 Size; glm::uvec4 Levels[4]; glm::vec4 Info; };

		uint32_t AddView(const ClusterView& view, bool camera);
		void AddJobs(std::vector<DrawBatch>& batches, const std::vector<DrawItem>& items, const DrawLists& lists, uint32_t view, uint32_t foliage);
		bool EnsurePipelines();
		bool PreparePyramid(DepthPyramid& pyramid, uint32_t width, uint32_t height) const;
		void BuildPyramid(PassContext& pc, DepthPyramid& pyramid);
		void Dispatch(PassContext& pc, VkPipeline pipeline);

		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE, m_PyramidSetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE, m_PyramidLayout = VK_NULL_HANDLE;
		VkPipeline m_First = VK_NULL_HANDLE, m_Again = VK_NULL_HANDLE, m_PyramidFirst = VK_NULL_HANDLE, m_PyramidNext = VK_NULL_HANDLE;
		bool m_Failed = false;

		Buffer m_Commands, m_Counters, m_Hidden;   // written and read on the GPU, by one view after another
		VkDescriptorSet m_Set = VK_NULL_HANDLE;    // of this frame
		std::vector<Job> m_Jobs;
		std::vector<View> m_Views;
		std::vector<ClusterView> m_Seen;           // (what m_Views was made from)
		std::vector<Chunk> m_Chunks;
		std::vector<uint32_t> m_Picked;            // (runs of the mesh being looked at)
		uint32_t m_CameraJobs = 0, m_CameraRoom = 0, m_Room = 0;
		bool m_Full = false;                       // (said once)
	};

}
