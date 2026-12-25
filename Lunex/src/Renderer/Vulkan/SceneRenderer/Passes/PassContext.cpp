#include "stpch.h"
#include "PassContext.h"

#include "Renderer/Shadows/ShadowLod.h"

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

	void DrawGeometry(VkCommandBuffer cmd, const DrawItem& d) {
		const VkBuffer vbs[2] = { d.Mesh->Vertices.Handle, d.Mesh->Bones.Handle };
		const VkDeviceSize offsets[2] = { 0, 0 };
		vkCmdBindVertexBuffers(cmd, 0, d.Skinned ? 2 : 1, vbs, offsets);
		vkCmdBindIndexBuffer(cmd, d.Mesh->Indices.Handle, 0, VK_INDEX_TYPE_UINT32);
		vkCmdDrawIndexed(cmd, d.Mesh->IndexCount, 1, 0, 0, 0);
	}

	void DrawShadowGeometry(VkCommandBuffer cmd, const DrawItem& d, float texel) {
		const GPUMesh& m = *d.Mesh;
		const bool coarse = UseShadowLod(m.CoarseCell, ModelScale(d.Model), texel);
		const VkBuffer vbs[2] = { m.Vertices.Handle, m.Bones.Handle };
		const VkDeviceSize offsets[2] = { 0, 0 };
		vkCmdBindVertexBuffers(cmd, 0, d.Skinned ? 2 : 1, vbs, offsets);
		vkCmdBindIndexBuffer(cmd, coarse ? m.CoarseIndices.Handle : m.Indices.Handle, 0, VK_INDEX_TYPE_UINT32);
		vkCmdDrawIndexed(cmd, coarse ? m.CoarseIndexCount : m.IndexCount, 1, 0, 0, 0);
	}

	void DrawMaterialMeshes(const PassContext& pc, const std::vector<DrawItem>& items) {
		const VkCommandBuffer cmd = pc.Cmd;
		const ScenePipelines& pipes = pc.Pipelines();
		VkPipeline bound = VK_NULL_HANDLE;
		VkDescriptorSet boundSet = VK_NULL_HANDLE;
		for (const DrawItem& d : items) {
			const VkPipeline pipeline = d.Pipeline ? d.Pipeline : (d.Skinned ? pipes.SkinnedPipe : pipes.MeshPipe);
			if (pipeline != bound) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
			if (d.Textures != boundSet) { vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Layout, 1, 1, &d.Textures, 0, nullptr); boundSet = d.Textures; }
			if (d.Pipeline) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Layout, 2, 1, &pc.Frame.GraphSet, 1, &d.ParamsOffset);
			PushDraw(pc, { d.Model, d.Material, d.Entity, d.BoneOffset, d.Skinned ? 1 : 0, d.PrevModel, d.PrevBones });
			if (d.BackFaces) {
				// Far side of the glass first, then the near side over it
				const VkBuffer vbs[2] = { d.Mesh->Vertices.Handle, d.Mesh->Bones.Handle };
				const VkDeviceSize offsets[2] = { 0, 0 };
				vkCmdBindVertexBuffers(cmd, 0, d.Skinned ? 2 : 1, vbs, offsets);
				vkCmdBindIndexBuffer(cmd, d.Mesh->Indices.Handle, 0, VK_INDEX_TYPE_UINT32);
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, d.BackFaces);
				vkCmdDrawIndexed(cmd, d.Mesh->IndexCount, 1, 0, 0, 0);
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
				pc.Stats.DrawCalls++;
			}
			DrawGeometry(cmd, d);
			pc.Stats.DrawCalls++;
			pc.Stats.Triangles += d.Mesh->IndexCount / 3;
		}
	}

}
