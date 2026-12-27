#include "stpch.h"
#include "TracedReflections.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Quality.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Log/Log.h"

#include <algorithm>
#include <utility>

namespace Lunex::VulkanScene {

	namespace {
		// shared/reflection_rays.glsl
		constexpr VkDeviceSize kRaySize = 24, kHitSize = 40;
		constexpr uint32_t kGroup = 8, kSamplers = 10, kImages = 2, kBuffers = 2, kBindings = kSamplers + kImages + kBuffers;
		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTrace = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
		constexpr VkAccessFlags2 kRead = VK_ACCESS_2_SHADER_READ_BIT, kWrite = VK_ACCESS_2_SHADER_WRITE_BIT;

		VkDescriptorType TypeOf(uint32_t binding) {
			return binding < kSamplers ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : binding < kSamplers + kImages ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		}
	}

	ReflectionSettings ReflectionSettingsOfView() {
		const PostProcessConfig& pp = PostProcessRenderer::ForView();
		// (a small card traces only what is sharper)
		return { pp.TracedReflectionsFullSize, pp.TracedReflectionRoughness * std::clamp(Quality::Get().EffectSamples, 0.4f, 1.0f), pp.TracedReflectionIntensity };
	}

	bool TracedReflections::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Pipelines[Apply]) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		VkDescriptorSetLayoutBinding b[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) b[i] = { i, TypeOf(i), 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
		m_SetLayout = CreateSetLayout(b, kBindings);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(Push), VK_SHADER_STAGE_COMPUTE_BIT);
		const char* files[kSteps] = { "reflections/rays.comp", "reflections/rays.comp", "reflections/shade.comp", "reflections/temporal.comp", "reflections/filter.comp", "reflections/apply.comp" };
		for (int i = 0; i < kSteps; i++) {
			std::vector<const char*> defines = { "TRACED", "COMPUTE" };
			if (i == MirrorRays) defines.push_back("MIRROR");
			VkShaderModule cs = CompileModule(RasterShaderSource(files[i]), ShaderStage::Compute, files[i], defines);
			m_Pipelines[i] = cs ? CreateComputePipeline(cs, m_Layout) : VK_NULL_HANDLE;
			if (cs) DestroyModule(cs);
			if (!m_Pipelines[i]) { m_Pipelines[Apply] = VK_NULL_HANDLE; LNX_LOG_ERROR("Traced reflections: no pipeline for {0}, they are not drawn", files[i]); return false; }
		}
		m_Failed = false;
		return true;
	}

	ReflectionTraceRequest TracedReflections::Reserve(uint32_t width, uint32_t height, bool fullSize) {
		if (m_Failed || width < 16 || height < 16) return {};
		const uint32_t w = fullSize ? width : (width + 1) / 2, h = fullSize ? height : (height + 1) / 2;
		if (w != m_Width || h != m_Height) {
			m_Width = w; m_Height = h;
			for (Ref<VulkanTexture2D>* t : { &m_Color[0], &m_Color[1], &m_Info, &m_OldColor[0], &m_OldColor[1], &m_OldInfo[0], &m_OldInfo[1] }) t->reset();
			DestroyBuffer(m_Rays);
			DestroyBuffer(m_Hits);
			m_Valid = false;
		}
		if (!m_Rays.Handle) {
			const VkDeviceSize count = static_cast<VkDeviceSize>(w) * h;
			m_Rays = CreateBuffer(count * kRaySize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			m_Hits = CreateBuffer(count * kHitSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		}
		return { m_Rays.Handle, m_Hits.Handle };
	}

	void TracedReflections::EnsureImages() {
		if (m_Info) return;
		RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(m_Width, m_Height, RHI::TextureFormat::RGBA16F);
		desc.IsStorage = true;
		for (Ref<VulkanTexture2D>* t : { &m_Color[0], &m_Color[1], &m_Info, &m_OldColor[0], &m_OldColor[1], &m_OldInfo[0], &m_OldInfo[1] }) *t = CreateRef<VulkanTexture2D>(desc);
		m_Valid = false;
	}

	VkDescriptorSet TracedReflections::MakeSet(const PassContext& pc, const VulkanTexture2D& color, const VulkanTexture2D& info, const VulkanTexture2D& outColor, const VulkanTexture2D& outInfo,
		const VulkanTexture2D* normals, const VulkanTexture2D* depth) const {
		auto& ctx = VulkanContext::Get();
		const ViewTargets& vt = pc.Targets;
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		// (what goes straight reads nothing else of the view)
		const auto of = [&](const Ref<VulkanTexture2D>& t) { return (normals ? normals : t.get())->GetView(); };
		const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		constexpr VkImageLayout kReadable = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kGeneral = VK_IMAGE_LAYOUT_GENERAL;
		const int old = 1 - m_Newest;
		const VkDescriptorImageInfo images[kSamplers + kImages] = {
			{ nearest, of(vt.NormalRough), kReadable }, { nearest, of(vt.Specular), kReadable },
			{ nearest, (depth ? depth : vt.Depth.get())->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
			{ nearest, of(vt.Velocity), kReadable }, { nearest, of(vt.Reflection), kReadable }, { linear, of(vt.SSR), kReadable },
			{ nearest, color.GetView(), kGeneral }, { nearest, info.GetView(), kGeneral },
			{ nearest, m_OldColor[old]->GetView(), kGeneral }, { nearest, m_OldInfo[old]->GetView(), kGeneral },
			{ VK_NULL_HANDLE, outColor.GetView(), kGeneral }, { VK_NULL_HANDLE, outInfo.GetView(), kGeneral },
		};
		const VkDescriptorBufferInfo buffers[kBuffers] = { { m_Rays.Handle, 0, VK_WHOLE_SIZE }, { m_Hits.Handle, 0, VK_WHOLE_SIZE } };
		VkWriteDescriptorSet writes[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) {
			const bool image = i < kSamplers + kImages;
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, TypeOf(i), image ? &images[i] : nullptr, image ? nullptr : &buffers[i - kSamplers - kImages], nullptr };
		}
		vkUpdateDescriptorSets(ctx.GetDevice(), kBindings, writes, 0, nullptr);
		return set;
	}

	void TracedReflections::Run(const PassContext& pc, Step step, VkDescriptorSet set, const Push& push, uint32_t width, uint32_t height) const {
		const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
		vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipelines[step]);
		vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 2, sets, 0, nullptr);
		vkCmdPushConstants(pc.Cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		vkCmdDispatch(pc.Cmd, (width + kGroup - 1) / kGroup, (height + kGroup - 1) / kGroup, 1);
	}

	void TracedReflections::Draw(PassContext& pc, VulkanPathTracer& tracer, const ReflectionSettings& settings, bool screen) {
		ViewTargets& vt = pc.Targets;
		const uint32_t W = pc.Width(), H = pc.Height();
		if (!m_Rays.Handle || !EnsurePipelines(pc.Pipelines().Set0Layout)) { Forget(); return; }
		EnsureImages();
		const VkCommandBuffer cmd = pc.Cmd;
		for (VulkanTexture2D* t : { vt.NormalRough.get(), vt.Specular.get(), vt.Velocity.get(), vt.Reflection.get(), vt.SSR.get() }) t->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		for (VulkanTexture2D* t : { vt.HDR.get(), m_Color[0].get(), m_Color[1].get(), m_Info.get(), m_OldColor[0].get(), m_OldColor[1].get(), m_OldInfo[0].get(), m_OldInfo[1].get() })
			t->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
		const int newest = m_Newest;
		const VulkanTexture2D &color = *m_OldColor[newest], &info = *m_OldInfo[newest];   // after the past is blended in
		const VkDescriptorSet first = MakeSet(pc, *m_Info, *m_Info, *m_Color[0], *m_Info), temporal = MakeSet(pc, *m_Color[0], *m_Info, color, info),
			smooth = MakeSet(pc, color, info, *m_Color[0], *m_Info), smoother = MakeSet(pc, *m_Color[0], info, *m_Color[1], *m_Info), apply = MakeSet(pc, *m_Color[1], info, *vt.HDR, *m_Info);
		if (!first || !temporal || !smooth || !smoother || !apply) { Forget(); return; }

		Push push{};
		push.Size = glm::ivec4(m_Width, m_Height, settings.FullSize ? 1 : 2, static_cast<int>(VulkanContext::Get().GetFrameNumber() & 0xFFFFF));
		push.Look = glm::vec4(std::clamp(settings.MaxRoughness, 0.05f, 1.0f), settings.Intensity, VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f, screen ? 1.0f : 0.0f);
		constexpr glm::ivec2 kOrder[4] = { { 0, 0 }, { 1, 1 }, { 1, 0 }, { 0, 1 } };
		push.Info = glm::ivec4(m_Valid ? 1 : 0, 1, settings.FullSize ? glm::ivec2(0) : kOrder[push.Size.w & 3]);
		const auto next = [&] { GpuBarrier(cmd, kCompute, kWrite, kCompute, kRead | kWrite); };

		// (the last frame wrote these buffers and images)
		GpuBarrier(cmd, kCompute | kTrace, kRead | kWrite, kCompute, kRead | kWrite);
		Run(pc, Rays, first, push, m_Width, m_Height);
		GpuBarrier(cmd, kCompute, kWrite, kTrace, kRead);
		const bool traced = tracer.TraceRasterReflections(cmd, m_Width, m_Height);
		GpuBarrier(cmd, kTrace, kWrite, kCompute, kRead);
		if (traced) {
			Run(pc, Shade, first, push, m_Width, m_Height);
			next();
			Run(pc, Temporal, temporal, push, m_Width, m_Height);
			next();
			Run(pc, Filter, smooth, push, m_Width, m_Height);
			next();
			push.Info.y = 2;
			Run(pc, Filter, smoother, push, m_Width, m_Height);
			next();
			Run(pc, Apply, apply, push, W, H);
			m_Newest = 1 - m_Newest;
		}
		m_Valid = traced;
		GpuBarrier(cmd, kCompute, kWrite, kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, kRead);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	TracedReflections::Mirror TracedReflections::Follow(PassContext& pc, VulkanPathTracer& tracer, const ReflectionSettings& settings, VulkanTexture2D& normals, VulkanTexture2D& depth) {
		if (!m_Rays.Handle || !EnsurePipelines(pc.Pipelines().Set0Layout)) return {};
		EnsureImages();
		const VkCommandBuffer cmd = pc.Cmd;
		normals.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		depth.Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		// (the images of this frame: Draw is done with them. Its past stays as it is)
		for (VulkanTexture2D* t : { m_Color[0].get(), m_Color[1].get(), m_Info.get(), m_OldColor[0].get(), m_OldColor[1].get(), m_OldInfo[0].get(), m_OldInfo[1].get() }) t->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
		const VkDescriptorSet first = MakeSet(pc, *m_Info, *m_Info, *m_Color[0], *m_Info, &normals, &depth), smooth = MakeSet(pc, *m_Color[0], *m_Info, *m_Color[1], *m_Info, &normals, &depth);
		if (!first || !smooth) return {};

		Push push{};
		push.Size = glm::ivec4(m_Width, m_Height, 1, static_cast<int>(VulkanContext::Get().GetFrameNumber() & 0xFFFFF));
		push.Look = glm::vec4(std::clamp(settings.MaxRoughness, 0.05f, 1.0f), settings.Intensity, VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f, 0.0f);
		push.Info = glm::ivec4(2, 1, 0, 0);
		GpuBarrier(cmd, kCompute | kTrace, kRead | kWrite, kCompute, kRead | kWrite);
		Run(pc, MirrorRays, first, push, m_Width, m_Height);
		GpuBarrier(cmd, kCompute, kWrite, kTrace, kRead);
		if (!tracer.TraceRasterReflections(cmd, m_Width, m_Height)) return {};
		GpuBarrier(cmd, kTrace, kWrite, kCompute, kRead);
		Run(pc, Shade, first, push, m_Width, m_Height);
		GpuBarrier(cmd, kCompute, kWrite, kCompute, kRead | kWrite);
		Run(pc, Filter, smooth, push, m_Width, m_Height);
		m_Color[1]->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		m_Info->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		return { m_Color[1].get(), m_Info.get() };
	}

}
