#include "stpch.h"
#include "ScenePasses.h"

#include <cstring>

// The decals (raster/lib/decal.glsl) over the G-buffer: the light, the occlusion and the reflections that come after
// see them as part of the surface

namespace Lunex::VulkanScene::Passes {

	namespace {
		VkDescriptorSet DecalSet(const PassContext& pc) {
			auto& ctx = VulkanContext::Get();
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pc.Pipelines().DecalSetLayout;
			VkDescriptorSet set = VK_NULL_HANDLE;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkDescriptorImageInfo images[3] = {
				{ nearest, pc.Targets.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
				{ nearest, pc.Targets.Entity->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ nearest, pc.Targets.DecalNormals->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			};
			const VkDescriptorBufferInfo buffers[2] = { { pc.Frame.Decals.Buf.Handle, 0, VK_WHOLE_SIZE }, { pc.Frame.DecalMovers.Buf.Handle, 0, VK_WHOLE_SIZE } };
			VkWriteDescriptorSet writes[5];
			for (uint32_t i = 0; i < 5; i++)
				writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, i < 3 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
					i < 3 ? &images[i] : nullptr, i < 3 ? nullptr : &buffers[i - 3], nullptr };
			vkUpdateDescriptorSets(ctx.GetDevice(), 5, writes, 0, nullptr);
			return set;
		}

		void Upload(FrameResources& frame, const SceneFrameData& data) {
			frame.Decals.Ensure(data.Decals.size() * sizeof(GPUDecal), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			auto* out = static_cast<GPUDecal*>(frame.Decals.Buf.Memory.Mapped);
			for (const DecalItem& item : data.Decals) *out++ = item.Data;
			// (a bit for every entity there may be: an index past the end would read what is not of it)
			constexpr size_t kWords = (1u << 20) / 32;
			frame.DecalMovers.Ensure(kWords * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			auto* movers = static_cast<uint32_t*>(frame.DecalMovers.Buf.Memory.Mapped);
			const size_t used = std::min(data.DecalMovers.size(), kWords);
			std::memcpy(movers, data.DecalMovers.data(), used * sizeof(uint32_t));
			std::memset(movers + used, 0, (kWords - used) * sizeof(uint32_t));
		}
	}

	void Decals(PassContext& pc, const SceneFrameData& data) {
		if (data.Decals.empty()) return;
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		const ScenePipelines& pipes = pc.Pipelines();
		Upload(pc.Frame, data);
		vt.EnsureDecalNormals();
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		vt.DecalNormals->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkImageCopy region{};
		region.srcSubresource = region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.extent = { pc.Width(), pc.Height(), 1 };
		vkCmdCopyImage(cmd, vt.NormalRough->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vt.DecalNormals->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
		vt.DecalNormals->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

		VulkanTexture2D* const targets[4] = { vt.Emission.get(), vt.NormalRough.get(), vt.Surface.get(), vt.Albedo.get() };
		VkRenderingAttachmentInfo colors[4];
		for (int i = 0; i < 4; i++) {
			targets[i]->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			colors[i] = Attachment(targets[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false);
		}
		// (the meshes were drawn into them, and the layout may be the same)
		GpuBarrier(cmd, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
		VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, false);
		depth.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 4, &depth);
		if (const VkDescriptorSet set = DecalSet(pc)) {
			BindFrameSet(pc, pipes.DecalLayout);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.DecalLayout, 3, 1, &set, 0, nullptr);
			for (size_t i = 0; i < data.Decals.size(); i++) {
				const DecalItem& item = data.Decals[i];
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.DecalLayout, 1, 1, &item.Textures, 0, nullptr);
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.DecalLayout, 2, 1, &pc.Frame.GraphSet, 1, &item.ParamsOffset);
				for (int add = 0; add < (item.Add ? 2 : 1); add++) {
					PushData push{ glm::mat4(1.0f) };
					push.Material = item.Data.Ids.z;
					push.Entity = static_cast<int>(i);
					push.Skinned = add;
					vkCmdPushConstants(cmd, pipes.DecalLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
					vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, add ? item.Add : item.Cover);
					vkCmdDraw(cmd, 36, 1, 0, 0);
					pc.Stats.DrawCalls++;
				}
			}
		}
		vkCmdEndRendering(cmd);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
