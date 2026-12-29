#pragma once

/**
 * @file PassContext.h
 * @brief What every pass of a view records with, and the small recording helpers they share:
 * dynamic rendering begin, attachments, post-process sets, fullscreen triangles and mesh draws.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/DrawBatches.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

#include <vector>

namespace Lunex::VulkanScene {

	struct PassContext {
		VkCommandBuffer Cmd = VK_NULL_HANDLE;
		SceneResources& Resources;
		ViewTargets& Targets;
		FrameResources& Frame;
		const VulkanRenderView& View;
		VulkanSceneRenderer::Statistics& Stats;

		// Size of the images the pass draws into: the scene's before the upscale, the view's after it
		uint32_t Width() const { return Targets.Width; }
		uint32_t Height() const { return Targets.Height; }
		ScenePipelines& Pipelines() const { return Resources.Pipelines; }
		// The light of the user for what is drawn over the scene. Null: the engine's. (The path tracer keeps its own: so does
		// what is drawn over its image)
		const ShaderCode* Style() const { return Targets.PathTraced ? nullptr : Resources.Pipelines.Style.get(); }
	};

	// ---- Rendering ----
	VkRenderingAttachmentInfo Attachment(VulkanTexture2D* tex, VkImageLayout layout, bool clear);
	// Begins dynamic rendering over the whole target and sets its viewport (GL row order)
	void BeginPass(VkCommandBuffer cmd, uint32_t w, uint32_t h, const VkRenderingAttachmentInfo* colors, uint32_t colorCount, const VkRenderingAttachmentInfo* depth);
	// Single color target, transitioned to attachment layout first
	void BeginColorPass(VkCommandBuffer cmd, VulkanTexture2D* target, bool clear);
	void SetViewport(VkCommandBuffer cmd, float x, float y, uint32_t w, uint32_t h);
	void DrawFullscreen(VkCommandBuffer cmd);

	// ---- Post-processing (PostLayout: three linear samplers) ----
	// From the frame pool; b and c default to a. Null when the pool is full
	VkDescriptorSet PostSet(const PassContext& pc, VulkanTexture2D* a, VulkanTexture2D* b, VulkanTexture2D* c = nullptr);
	void BindPostSet(const PassContext& pc, VkDescriptorSet set);
	void PushPost(const PassContext& pc, const PostPush& push);

	// ---- Passes that look back in time (MotionLayout: color, velocity, depth, `extra`) ----
	// Images in shader-read layout (depth included); null when the pool is full
	VkDescriptorSet MotionSet(const PassContext& pc, VulkanTexture2D* color, VulkanTexture2D* extra);
	void BindMotion(const PassContext& pc, VkPipeline pipeline, VkDescriptorSet set, const PostMatrixPush& push);
	// The motion part of the push (B, Flags.y, Reproject); `meshMotion`: the velocity image is valid
	PostMatrixPush MotionPush(const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool meshMotion);

	// ---- Meshes (mesh layout, set 0 = frame) ----
	void BindFrameSet(const PassContext& pc, VkPipelineLayout layout);
	void PushDraw(const PassContext& pc, const PushData& push);
	// Vertices (+ bones when skinned), indices, then the indexed draw
	void DrawGeometry(VkCommandBuffer cmd, const DrawItem& d, uint32_t instances = 1, uint32_t firstInstance = 0, int lod = kLodFull);
	// A batch of shadow casters like `d`: its coarse triangles when the batch says so
	// The bricks of a batch that has them (foliage), leaving `push` as it was. Another pipeline is bound after it
	void DrawShadowVoxels(const PassContext& pc, const DrawItem& d, const DrawBatch& batch, VkPipeline pipeline, const PushData& push);
	void DrawShadowGeometry(const PassContext& pc, const DrawItem& d, const DrawBatch& batch);
	// Batches of `items` with their materials: classic or graph pipeline, texture set, graph params; counted in the stats
	void DrawMaterialMeshes(const PassContext& pc, const std::vector<DrawItem>& items, const std::vector<DrawBatch>& batches);
	// What ClusterCulling::CullAgain found of them
	void DrawMaterialClustersAgain(const PassContext& pc, const std::vector<DrawItem>& items, const std::vector<DrawBatch>& batches);

}
