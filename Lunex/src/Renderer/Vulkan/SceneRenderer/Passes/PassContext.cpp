#include "stpch.h"
#include "PassContext.h"

namespace Lunex::VulkanScene {

	VkRenderingAttachmentInfo Attachment(VulkanTexture2D* tex, VkImageLayout layout, bool clear) {
		VkRenderingAttachmentInfo a{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
		a.imageView = tex->GetView();
		a.imageLayout = layout;
		a.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
		a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		return a;
	}

	void SetViewport(VkCommandBuffer cmd, float x, float y, uint32_t w, uint32_t h) {
		// Positive height: NDC -1 -> row 0, so image rows match the GL framebuffer
		VkViewport viewport{ x, y, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f };
		VkRect2D scissor{ { static_cast<int32_t>(x), static_cast<int32_t>(y) }, { w, h } };
		vkCmdSetViewport(cmd, 0, 1, &viewport);
		vkCmdSetScissor(cmd, 0, 1, &scissor);
	}

	void BeginPass(VkCommandBuffer cmd, uint32_t w, uint32_t h, const VkRenderingAttachmentInfo* colors, uint32_t colorCount, const VkRenderingAttachmentInfo* depth) {
		VkRenderingInfo info{ VK_STRUCTURE_TYPE_RENDERING_INFO };
		info.renderArea = { { 0, 0 }, { w, h } };
		info.layerCount = 1;
		info.colorAttachmentCount = colorCount;
		info.pColorAttachments = colors;
		info.pDepthAttachment = depth;
		vkCmdBeginRendering(cmd, &info);
		SetViewport(cmd, 0.0f, 0.0f, w, h);
	}

	void BeginColorPass(VkCommandBuffer cmd, VulkanTexture2D* target, bool clear) {
		target->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo a = Attachment(target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, clear);
		BeginPass(cmd, target->GetWidth(), target->GetHeight(), &a, 1, nullptr);
	}

	void DrawFullscreen(VkCommandBuffer cmd) { vkCmdDraw(cmd, 3, 1, 0, 0); }

	VkDescriptorSet PostSet(const PassContext& pc, VulkanTexture2D* a, VulkanTexture2D* b, VulkanTexture2D* c) {
		auto& ctx = VulkanContext::Get();
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &pc.Pipelines().PostSetLayout;
		VkDescriptorSet set = VK_NULL_HANDLE;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		VkDescriptorImageInfo images[3] = {
			{ linear, a->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			{ linear, (b ? b : a)->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			{ linear, (c ? c : a)->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
		};
		VkWriteDescriptorSet writes[3];
		for (uint32_t i = 0; i < 3; i++)
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
		vkUpdateDescriptorSets(ctx.GetDevice(), 3, writes, 0, nullptr);
		return set;
	}

	VkDescriptorSet MotionSet(const PassContext& pc, VulkanTexture2D* color, VulkanTexture2D* extra) {
		auto& ctx = VulkanContext::Get();
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &pc.Pipelines().MotionSetLayout;
		VkDescriptorSet set = VK_NULL_HANDLE;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const ViewTargets& vt = pc.Targets;
		constexpr VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		const VkDescriptorImageInfo images[4] = {
			{ linear, color->GetView(), read },
			{ nearest, vt.Velocity->GetView(), read },
			{ nearest, vt.Depth->GetView(), read },
			{ extra && extra == vt.Entity.get() ? nearest : linear, (extra ? extra : color)->GetView(), read },   // (entity IDs are integers: no filter)
		};
		VkWriteDescriptorSet writes[4];
		for (uint32_t i = 0; i < 4; i++)
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
		vkUpdateDescriptorSets(ctx.GetDevice(), 4, writes, 0, nullptr);
		return set;
	}

	PostMatrixPush MotionPush(const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool meshMotion) {
		PostMatrixPush push{};
		push.P.B = glm::vec4(VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
		push.P.Flags.y = meshMotion ? 1 : 0;
		push.Matrix = prevViewProj * glm::inverse(viewProj);
		return push;
	}

	void BindMotion(const PassContext& pc, VkPipeline pipeline, VkDescriptorSet set, const PostMatrixPush& push) {
		const ScenePipelines& pipes = pc.Pipelines();
		vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.MotionLayout, 0, 1, &set, 0, nullptr);
		vkCmdPushConstants(pc.Cmd, pipes.MotionLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
	}

	void BindPostSet(const PassContext& pc, VkDescriptorSet set) {
		vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().PostLayout, 0, 1, &set, 0, nullptr);
	}

	void PushPost(const PassContext& pc, const PostPush& push) {
		vkCmdPushConstants(pc.Cmd, pc.Pipelines().PostLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
	}

	void BindFrameSet(const PassContext& pc, VkPipelineLayout layout) {
		vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &pc.Frame.Set0, 0, nullptr);
	}

	void PushDraw(const PassContext& pc, const PushData& push) {
		vkCmdPushConstants(pc.Cmd, pc.Pipelines().Layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
	}

	namespace {
		void BindGeometry(VkCommandBuffer cmd, const DrawItem& d, VkBuffer indices) {
			const VkBuffer vbs[2] = { d.Mesh->Vertices.Handle, d.Mesh->Bones.Handle };
			const VkDeviceSize offsets[2] = { 0, 0 };
			vkCmdBindVertexBuffers(cmd, 0, d.Skinned ? 2 : 1, vbs, offsets);
			vkCmdBindIndexBuffer(cmd, indices, 0, VK_INDEX_TYPE_UINT32);
		}
	}

	void DrawGeometry(VkCommandBuffer cmd, const DrawItem& d, uint32_t instances, uint32_t firstInstance, int lod) {
		const GPUMesh& m = *d.Mesh;
		if (lod == kLodFull) {
			BindGeometry(cmd, d, m.Indices.Handle);
			vkCmdDrawIndexed(cmd, m.IndexCount, instances, 0, 0, firstInstance);
			return;
		}
		BindGeometry(cmd, d, m.LodIndices.Handle);
		vkCmdDrawIndexed(cmd, m.Lods.Level[lod].Count, instances, m.Lods.Level[lod].First, 0, firstInstance);
	}

	void DrawShadowGeometry(const PassContext& pc, const DrawItem& d, const DrawBatch& batch) {
		const VkCommandBuffer cmd = pc.Cmd;
		if (batch.Job >= 0) { pc.Resources.Clusters.Draw(cmd, *d.Mesh, batch.Job, false); return; }   // (its bricks: DrawShadowVoxels)
		if (batch.Lod != kLodCoarse) { DrawGeometry(cmd, d, batch.Count, batch.FirstInstance, batch.Lod); return; }
		BindGeometry(cmd, d, d.Mesh->CoarseIndices.Handle);
		vkCmdDrawIndexed(cmd, d.Mesh->CoarseIndexCount, batch.Count, 0, 0, batch.FirstInstance);
	}

	void DrawShadowVoxels(const PassContext& pc, const DrawItem& d, const DrawBatch& batch, VkPipeline pipeline, const PushData& push) {
		vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		ClusterCulling::PushVoxels(pc, *d.Mesh, push);
		pc.Resources.Clusters.Draw(pc.Cmd, *d.Mesh, batch.VoxelJob, false);
		PushDraw(pc, push);
	}

	namespace {
	void DrawMaterials(const PassContext& pc, const std::vector<DrawItem>& items, const std::vector<DrawBatch>& batches, bool again) {
		const VkCommandBuffer cmd = pc.Cmd;
		const ScenePipelines& pipes = pc.Pipelines();
		VkPipeline bound = VK_NULL_HANDLE;
		VkDescriptorSet boundSet = VK_NULL_HANDLE;
		for (const DrawBatch& batch : batches) {
			if (again && batch.Job < 0) continue;
			const DrawItem& d = items[batch.Item];
			const VkPipeline pipeline = d.Pipeline ? d.Pipeline : (d.Skinned ? pipes.SkinnedPipe : pipes.MeshPipe);
			if (pipeline != bound) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
			if (d.Textures != boundSet) { vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Layout, 1, 1, &d.Textures, 0, nullptr); boundSet = d.Textures; }
			if (d.Pipeline) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Layout, 2, 1, &pc.Frame.GraphSet, 1, &d.ParamsOffset);
			// (the rest of each object is in its instance)
			PushData push{ glm::mat4(1.0f) };
			push.Material = d.Material;
			PushDraw(pc, push);
			if (batch.Job >= 0) {
				pc.Resources.Clusters.Draw(cmd, *d.Mesh, batch.Job, again);
				pc.Stats.DrawCalls++;
				if (batch.VoxelJob >= 0 && d.Voxels) {
					vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bound = d.Voxels);
					ClusterCulling::PushVoxels(pc, *d.Mesh, push);
					pc.Resources.Clusters.Draw(cmd, *d.Mesh, batch.VoxelJob, again);
					pc.Stats.DrawCalls++;
				}
				if (again) continue;
				pc.Stats.Instances += batch.Count;   // (the triangles: ClusterCulling::ReadStatistics)
				pc.Stats.FullTriangles += d.Mesh->IndexCount / 3 * batch.Count;
				continue;
			}
			if (d.BackFaces) {
				// Far side of the glass first, then the near side over it
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, d.BackFaces);
				DrawGeometry(cmd, d, batch.Count, batch.FirstInstance, batch.Lod);
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
				pc.Stats.DrawCalls++;
			}
			DrawGeometry(cmd, d, batch.Count, batch.FirstInstance, batch.Lod);
			pc.Stats.DrawCalls++;
			pc.Stats.Instances += batch.Count;
			pc.Stats.Triangles += (batch.Lod == kLodFull ? d.Mesh->IndexCount : d.Mesh->Lods.Level[batch.Lod].Count) / 3 * batch.Count;
			pc.Stats.FullTriangles += d.Mesh->IndexCount / 3 * batch.Count;
		}
	}
	}

	void DrawMaterialMeshes(const PassContext& pc, const std::vector<DrawItem>& items, const std::vector<DrawBatch>& batches) { DrawMaterials(pc, items, batches, false); }
	void DrawMaterialClustersAgain(const PassContext& pc, const std::vector<DrawItem>& items, const std::vector<DrawBatch>& batches) { DrawMaterials(pc, items, batches, true); }

}
