#include "stpch.h"
#include "WaterRenderer.h"

#include "Log/Log.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Style/StyleSource.h"
#include "Renderer/Water/WaterSurface.h"
#include "RHI/Vulkan/VulkanContext.h"

namespace Lunex::VulkanScene {

	namespace {
		constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		constexpr uint32_t kBindings = 4;   // vertices, depth of the scene, traced reflections and their distances

		PipelineDesc InsidePass() {
			PipelineDesc d;
			d.Colors = { kHDRFormat };
			d.BlendMode = Blend::Premultiplied;
			return d;
		}
		PipelineDesc SurfacePass() {
			PipelineDesc d;
			d.Colors = { kHDRFormat, kEntityFormat };
			d.WriteEntity = true;
			d.BlendMode = Blend::Premultiplied;
			d.Depth = kDepthFormat;
			d.DepthTest = d.DepthWrite = true;
			d.ClipControl = true;
			return d;
		}
		VkPipeline Build(PipelineDesc d, VkPipelineLayout layout, const char* vertex, const std::vector<const char*>& defines, const ShaderCode* style = nullptr) {
			std::string source = RasterShaderSource("water/water.frag");
			if (style) StyleSource::Insert(source, *style, StyleSource::Api::Vulkan);
			d.VS = CompileModule(RasterShaderSource(vertex), ShaderStage::Vertex, vertex);
			d.FS = CompileModule(source, ShaderStage::Fragment, "water/water.frag", defines, style != nullptr);
			d.Layout = layout;
			const VkPipeline pipeline = d.VS && d.FS ? CreatePipeline(d) : VK_NULL_HANDLE;
			if (d.VS) DestroyModule(d.VS);
			if (d.FS) DestroyModule(d.FS);
			return pipeline;
		}
	}

	bool WaterRenderer::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Surface) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		VkDescriptorSetLayoutBinding bindings[kBindings] = { { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kStages, nullptr } };
		for (uint32_t i = 1; i < kBindings; i++) bindings[i] = { i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
		m_SetLayout = CreateSetLayout(bindings, kBindings);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(glm::ivec4), kStages);
		m_Inside = Build(InsidePass(), m_Layout, "scene/fullscreen.vert", { "INSIDE" });
		PipelineDesc reflector = SurfacePass();
		reflector.Colors = { kHDRFormat };
		reflector.WriteEntity = false;
		reflector.BlendMode = Blend::None;
		if (m_Inside) m_Reflector = Build(reflector, m_Layout, "water/water.vert", { "REFLECTOR" });
		if (m_Reflector) m_Surface = Build(SurfacePass(), m_Layout, "water/water.vert", {});
		if (!m_Surface) { LNX_LOG_ERROR("Water: no pipeline, it is not drawn"); return false; }
		m_Failed = false;
		return true;
	}

	void WaterRenderer::Draw(PassContext& pc, const SceneFrameData& data, bool traced) {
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

		const auto makeSet = [&](size_t i, const VulkanTexture2D& depth, const TracedReflections::Mirror& mirror) {
			VkDescriptorSet set = VK_NULL_HANDLE;
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &m_SetLayout;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VkDescriptorSet(VK_NULL_HANDLE);
			const VkDescriptorBufferInfo buffer{ pc.Frame.Water.Buf.Handle, offsets[i], bytes(*data.Water[i]) };
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkDescriptorImageInfo behind{ nearest, depth.GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
			const auto image = [&](const VulkanTexture2D* t) { return t ? VkDescriptorImageInfo{ nearest, t->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } : behind; };   // (not read)
			const VkDescriptorImageInfo images[kBindings - 1] = { behind, image(mirror.Color), image(mirror.Info) };
			const VkWriteDescriptorSet writes[2] = {
				{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffer, nullptr },
				{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, kBindings - 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, images, nullptr, nullptr } };
			vkUpdateDescriptorSets(ctx.GetDevice(), 2, writes, 0, nullptr);
			return set;
		};
		const auto bind = [&](VkPipeline pipeline, VkDescriptorSet set, uint32_t width, uint32_t height, bool mirrored) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const glm::ivec4 push(ctx.HasDepthClipControl() ? 1 : 0, mirrored ? 1 : 0, width, height);
			vkCmdPushConstants(cmd, m_Layout, kStages, 0, sizeof(push), &push);
		};

		// ---- What is behind it ----
		vt.CopyHDRToSceneColor(cmd);
		vt.CopyDepthToSceneDepth(cmd);

		// ---- What it reflects ----
		TracedReflections::Mirror mirror;
		TracedReflections& reflections = pc.Resources.Reflections;
		if (const uint32_t w = reflections.GetWidth(), h = reflections.GetHeight(); traced && w && h) {
			if (!m_Normals || m_Normals->GetWidth() != w || m_Normals->GetHeight() != h) {
				m_Normals = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(w, h, RHI::TextureFormat::RGBA16F));
				m_Depth = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(w, h, RHI::TextureFormat::Depth32F));
			}
			m_Normals->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			m_Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
			const VkRenderingAttachmentInfo normals = Attachment(m_Normals.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
			VkRenderingAttachmentInfo nearest = Attachment(m_Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, true);
			nearest.clearValue.depthStencil = { 1.0f, 0 };
			BeginPass(cmd, w, h, &normals, 1, &nearest);
			for (size_t i = 0; i < data.Water.size(); i++) {
				const VkDescriptorSet set = makeSet(i, *vt.SceneDepth, {});
				if (!set) break;
				bind(m_Reflector, set, w, h, false);
				vkCmdDraw(cmd, data.Water[i]->DrawCount(), 1, 0, 0);
				pc.Stats.DrawCalls++;
			}
			vkCmdEndRendering(cmd);
			mirror = reflections.Follow(pc, VulkanPathTracer::Get(), ReflectionSettingsOfView(), *m_Normals, *m_Depth);
		}

		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		const VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
		};
		const VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, false);
		// (with the light of the user, when the scene has one)
		const VkPipeline surface = pc.Pipelines().GetStyled(ScenePipelines::kWaterSurface, pc.Style(), m_Surface,
			[&](const ShaderCode& code) { return Build(SurfacePass(), m_Layout, "water/water.vert", {}, &code); });
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
		for (size_t i = 0; i < data.Water.size(); i++) {
			const VkDescriptorSet set = makeSet(i, *vt.SceneDepth, mirror);
			if (!set) break;
			bind(surface, set, pc.Width(), pc.Height(), mirror.Color != nullptr);
			vkCmdDraw(cmd, data.Water[i]->DrawCount(), 1, 0, 0);
			pc.Stats.DrawCalls++;
		}
		vkCmdEndRendering(cmd);

		// ---- The eye is in it ----
		if (data.WaterInside >= 0) {
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
			if (const VkDescriptorSet set = makeSet(static_cast<size_t>(data.WaterInside), *vt.Depth, {})) {
				BeginColorPass(cmd, vt.HDR.get(), false);
				const VkPipeline inside = pc.Pipelines().GetStyled(ScenePipelines::kWaterInside, pc.Style(), m_Inside,
					[&](const ShaderCode& code) { return Build(InsidePass(), m_Layout, "scene/fullscreen.vert", { "INSIDE" }, &code); });
				bind(inside, set, pc.Width(), pc.Height(), false);
				DrawFullscreen(cmd);
				vkCmdEndRendering(cmd);
			}
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		}
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

}
