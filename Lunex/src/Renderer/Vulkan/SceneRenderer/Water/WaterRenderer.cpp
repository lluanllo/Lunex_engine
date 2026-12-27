#include "stpch.h"
#include "WaterRenderer.h"

#include "Log/Log.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Water/WaterSurface.h"
#include "RHI/Vulkan/VulkanContext.h"

namespace Lunex::VulkanScene {

	namespace {
		constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	}

	bool WaterRenderer::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Surface) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		const VkDescriptorSetLayoutBinding bindings[2] = { { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kStages, nullptr },
			{ 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr } };
		m_SetLayout = CreateSetLayout(bindings, 2);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(glm::ivec4), kStages);
		const auto build = [&](const char* vertex, const std::vector<const char*>& defines, PipelineDesc d) {
			d.VS = CompileModule(RasterShaderSource(vertex), ShaderStage::Vertex, vertex);
			d.FS = CompileModule(RasterShaderSource("water/water.frag"), ShaderStage::Fragment, "water/water.frag", defines);
			d.Layout = m_Layout;
			const VkPipeline pipeline = d.VS && d.FS ? CreatePipeline(d) : VK_NULL_HANDLE;
			if (d.VS) DestroyModule(d.VS);
			if (d.FS) DestroyModule(d.FS);
			return pipeline;
		};
		PipelineDesc inside;
		inside.Colors = { kHDRFormat };
		inside.BlendMode = Blend::Premultiplied;
		m_Inside = build("scene/fullscreen.vert", { "INSIDE" }, inside);
		PipelineDesc surface;
		surface.Colors = { kHDRFormat, kEntityFormat };
		surface.WriteEntity = true;
		surface.BlendMode = Blend::Premultiplied;
		surface.Depth = kDepthFormat;
		surface.DepthTest = surface.DepthWrite = true;
		surface.ClipControl = true;
		if (m_Inside) m_Surface = build("water/water.vert", {}, surface);
		if (!m_Surface) { LNX_LOG_ERROR("Water: no pipeline, it is not drawn"); return false; }
		m_Failed = false;
		return true;
	}

	void WaterRenderer::Draw(PassContext& pc, const SceneFrameData& data) {
		if (data.Water.empty() || pc.Width() < 16 || pc.Height() < 16 || !EnsurePipelines(pc.Pipelines().Set0Layout)) return;
		auto& ctx = VulkanContext::Get();
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;

		// ---- Their vertices ----
		const VkDeviceSize align = pc.Resources.StorageAlign;
		VkDeviceSize size = 0;
		std::vector<VkDeviceSize> offsets;
		const auto bytes = [](const WaterSurface& w) { return static_cast<VkDeviceSize>(sizeof(WaterLook) + w.Vertices.size() * sizeof(WaterVertex)); };
		for (const WaterSurface* w : data.Water) {
			offsets.push_back(size);
			size += (bytes(*w) + align - 1) / align * align;
		}
		pc.Frame.Water.Ensure(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		uint8_t* const mapped = static_cast<uint8_t*>(pc.Frame.Water.Buf.Memory.Mapped);
		for (size_t i = 0; i < data.Water.size(); i++) {
			const WaterSurface& w = *data.Water[i];
			WaterLook look = w.Look;
			look.Eye = data.WaterPlane;
			std::memcpy(mapped + offsets[i], &look, sizeof(WaterLook));
			std::memcpy(mapped + offsets[i] + sizeof(WaterLook), w.Vertices.data(), w.Vertices.size() * sizeof(WaterVertex));
		}

		const auto makeSet = [&](size_t i, VulkanTexture2D& depth) {
			VkDescriptorSet set = VK_NULL_HANDLE;
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &m_SetLayout;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VkDescriptorSet(VK_NULL_HANDLE);
			const VkDescriptorBufferInfo buffer{ pc.Frame.Water.Buf.Handle, offsets[i], bytes(*data.Water[i]) };
			const VkDescriptorImageInfo image{ ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
				depth.GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
			const VkWriteDescriptorSet writes[2] = {
				{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffer, nullptr },
				{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr } };
			vkUpdateDescriptorSets(ctx.GetDevice(), 2, writes, 0, nullptr);
			return set;
		};
		const auto bind = [&](VkPipeline pipeline, VkDescriptorSet set) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const glm::ivec4 push(ctx.HasDepthClipControl() ? 1 : 0, 0, 0, 0);
			vkCmdPushConstants(cmd, m_Layout, kStages, 0, sizeof(push), &push);
		};

		// ---- What is behind it ----
		vt.CopyHDRToSceneColor(cmd);
		vt.CopyDepthToSceneDepth(cmd);

		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		const VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
		};
		const VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, false);
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
		for (size_t i = 0; i < data.Water.size(); i++) {
			const VkDescriptorSet set = makeSet(i, *vt.SceneDepth);
			if (!set) break;
			bind(m_Surface, set);
			vkCmdDraw(cmd, data.Water[i]->DrawCount(), 1, 0, 0);
			pc.Stats.DrawCalls++;
		}
		vkCmdEndRendering(cmd);

		// ---- The eye is in it ----
		if (data.WaterInside >= 0) {
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
			if (const VkDescriptorSet set = makeSet(static_cast<size_t>(data.WaterInside), *vt.Depth)) {
				BeginColorPass(cmd, vt.HDR.get(), false);
				bind(m_Inside, set);
				DrawFullscreen(cmd);
				vkCmdEndRendering(cmd);
			}
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		}
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

}
