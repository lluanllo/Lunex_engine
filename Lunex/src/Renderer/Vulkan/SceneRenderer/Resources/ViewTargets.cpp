#include "stpch.h"
#include "ViewTargets.h"

#include <algorithm>

namespace Lunex::VulkanScene {

	namespace {
		uint32_t MipCount(uint32_t w, uint32_t h) {
			uint32_t m = 1;
			while ((std::max(w, h) >> m) > 0) m++;
			return m;
		}

		Ref<VulkanTexture2D> Target(uint32_t w, uint32_t h, RHI::TextureFormat format) {
			return CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(w, h, format));
		}

		// HDR images rotate (HDR, Blur, the upscaler's output): all of them can be written by the upscaler
		Ref<VulkanTexture2D> HDRTarget(uint32_t w, uint32_t h) {
			RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(w, h, RHI::TextureFormat::RGBA16F);
			desc.IsStorage = true;
			return CreateRef<VulkanTexture2D>(desc);
		}

		bool SizeIs(const Ref<VulkanTexture2D>& t, uint32_t w, uint32_t h) { return t && t->GetWidth() == w && t->GetHeight() == h; }
	}

	void ViewTargets::SwapToRender() {
		if (m_SwappedHDR) std::swap(HDR, Upscale.HDR);
		if (m_SwappedAttributes) {
			std::swap(Depth, Upscale.Depth);
			std::swap(Entity, Upscale.Entity);
			std::swap(Velocity, Upscale.Velocity);
		}
		m_SwappedHDR = m_SwappedAttributes = false;
		Width = RenderWidth;
		Height = RenderHeight;
	}

	void ViewTargets::SwapToOutput() {
		std::swap(HDR, Upscale.HDR);
		m_SwappedHDR = true;
		if (Upscales()) {
			std::swap(Depth, Upscale.Depth);
			std::swap(Entity, Upscale.Entity);
			std::swap(Velocity, Upscale.Velocity);
			m_SwappedAttributes = true;
		}
		Width = OutputWidth;
		Height = OutputHeight;
	}

	void ViewTargets::EnsureUpscaleImages(Upscaler method) {
		if (UpscaledBy != method) { UpscaledBy = method; UpscaleValid = false; }
		if (!SizeIs(Upscale.HDR, OutputWidth, OutputHeight)) { Upscale.HDR = HDRTarget(OutputWidth, OutputHeight); UpscaleValid = false; }
		if (method == Upscaler::Dlss) {
			if (!SizeIs(Upscale.Motion, RenderWidth, RenderHeight)) Upscale.Motion = Target(RenderWidth, RenderHeight, RHI::TextureFormat::RG16F);
			Upscale.History.reset(); Upscale.Next.reset();
		}
		else if (!SizeIs(Upscale.History, OutputWidth, OutputHeight)) {
			for (auto* t : { &Upscale.History, &Upscale.Next }) *t = Target(OutputWidth, OutputHeight, RHI::TextureFormat::RGBA16F);
			Upscale.Motion.reset();
			UpscaleValid = false;
		}
		if (!Upscales()) {
			Upscale.Depth.reset(); Upscale.Entity.reset(); Upscale.Velocity.reset();
			return;
		}
		if (!SizeIs(Upscale.Depth, OutputWidth, OutputHeight)) {
			Upscale.Depth = Target(OutputWidth, OutputHeight, RHI::TextureFormat::Depth32F);
			Upscale.Entity = Target(OutputWidth, OutputHeight, RHI::TextureFormat::R32I);
			Upscale.Velocity = Target(OutputWidth, OutputHeight, RHI::TextureFormat::RG16F);
		}
	}

	const Ref<VulkanTexture2D>& ViewTargets::EnsureBlur() {
		if (!SizeIs(Blur, Width, Height)) Blur = HDRTarget(Width, Height);
		return Blur;
	}

	void ViewTargets::Resize(uint32_t outputW, uint32_t outputH, uint32_t renderW, uint32_t renderH) {
		SwapToRender();
		if (HDR && OutputWidth == outputW && OutputHeight == outputH && RenderWidth == renderW && RenderHeight == renderH) return;
		const bool renderChanged = !HDR || RenderWidth != renderW || RenderHeight != renderH;
		OutputWidth = outputW; OutputHeight = outputH;
		RenderWidth = renderW; RenderHeight = renderH;
		Width = renderW; Height = renderH;
		const uint32_t w = renderW, h = renderH;
		Upscale = {};
		UpscaleValid = false;
		SceneColor.reset();
		SceneDepth.reset();
		for (auto* t : { &LiquidDistance[0], &LiquidDistance[1], &LiquidNearest, &LiquidThickness }) t->reset();
		DecalNormals.reset();
		Bloom.clear();
		Flare.reset();
		Blur.reset();
		GodRays.reset();
		TemporalHistory.reset(); TemporalNext.reset(); ToneMapped.reset(); Styled.reset();
		TemporalValid = false;
		GITrace.reset(); GIHistory[0].reset(); GIHistory[1].reset(); GIFilter.reset();
		GIValid = false;
		Volume[0].reset(); Volume[1].reset();
		Fog = {};
		Occlusion[0].reset(); Occlusion[1].reset();
		if (HDR) {
			if (renderChanged) {
				for (auto* tex : { &HDR, &Entity, &Depth, &NormalRough, &Specular, &Reflection, &Albedo, &Emission, &Surface, &Lobes, &Velocity }) (*tex)->Resize(w, h);
				SSR->Resize(SSRWidth(), SSRHeight());
			}
			for (auto* tex : { &Output, &Mask }) (*tex)->Resize(outputW, outputH);
			return;
		}
		Emission = Target(w, h, RHI::TextureFormat::RGBA16F);
		Surface = Target(w, h, RHI::TextureFormat::RGBA8);
		Lobes = Target(w, h, RHI::TextureFormat::RGBA32I);
		Velocity = Target(w, h, RHI::TextureFormat::RG16F);
		Albedo = Target(w, h, RHI::TextureFormat::RGBA8);
		NormalRough = Target(w, h, RHI::TextureFormat::RGBA16F);
		Specular = Target(w, h, RHI::TextureFormat::RGBA8);
		SSR = Target(SSRWidth(), SSRHeight(), RHI::TextureFormat::RGBA16F);
		Reflection = Target(w, h, RHI::TextureFormat::RGBA16F);
		HDR = HDRTarget(w, h);
		Entity = Target(w, h, RHI::TextureFormat::R32I);
		Depth = Target(w, h, RHI::TextureFormat::Depth32F);
		Output = Target(outputW, outputH, RHI::TextureFormat::RGBA8);
		Mask = Target(outputW, outputH, RHI::TextureFormat::RGBA8);
	}

	const Ref<VulkanTexture2D>& ViewTargets::GetSceneColor() {
		if (!SceneColor) {
			RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(Width, Height, RHI::TextureFormat::RGBA16F);
			desc.MipLevels = MipCount(Width, Height);
			SceneColor = CreateRef<VulkanTexture2D>(desc);
		}
		return SceneColor;
	}

	void ViewTargets::EnsureBloom(int levels) {
		if (static_cast<int>(Bloom.size()) == levels) return;
		Bloom.clear();
		for (int i = 0; i < levels; i++)
			Bloom.push_back(Target(std::max(1u, Width >> (i + 1)), std::max(1u, Height >> (i + 1)), RHI::TextureFormat::RGBA16F));
	}

	void ViewTargets::EnsureGI() {
		if (GITrace) return;
		const RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(Width / 2, Height / 2, RHI::TextureFormat::RGBA16F);
		for (auto* t : { &GITrace, &GIHistory[0], &GIHistory[1], &GIFilter }) *t = CreateRef<VulkanTexture2D>(desc);
		GIValid = false;
	}

	void ViewTargets::EnsureVolume() {
		if (Volume[0]) return;
		for (auto& t : Volume) t = Target(std::max(1u, Width / 2), std::max(1u, Height / 2), RHI::TextureFormat::RGBA16F);
	}

	void ViewTargets::EnsureOcclusion() {
		if (Occlusion[0]) return;
		for (auto& t : Occlusion) t = Target(Width, Height, RHI::TextureFormat::R16F);
	}

	void ViewTargets::EnsureLiquid() {
		if (SizeIs(LiquidNearest, Width, Height)) return;
		for (auto& t : LiquidDistance) t = Target(Width, Height, RHI::TextureFormat::R32F);
		LiquidNearest = Target(Width, Height, RHI::TextureFormat::Depth32F);
		LiquidThickness = Target(std::max(1u, Width / 2), std::max(1u, Height / 2), RHI::TextureFormat::RG16F);
	}

	void ViewTargets::EnsureDecalNormals() {
		if (!DecalNormals) DecalNormals = Target(Width, Height, RHI::TextureFormat::RGBA16F);
	}

	void ViewTargets::CopyDepthToSceneDepth(VkCommandBuffer cmd) {
		if (!SizeIs(SceneDepth, Width, Height)) SceneDepth = Target(Width, Height, RHI::TextureFormat::Depth32F);
		Depth->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		SceneDepth->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkImageCopy copy{};
		copy.srcSubresource = copy.dstSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 };
		copy.extent = { Width, Height, 1 };
		vkCmdCopyImage(cmd, Depth->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, SceneDepth->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
		Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		SceneDepth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}

	void ViewTargets::CopyHDRToSceneColor(VkCommandBuffer cmd) {
		const Ref<VulkanTexture2D>& dst = GetSceneColor();
		const uint32_t mips = dst->GetMipLevels();
		HDR->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		dst->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkImageBlit blit{};
		blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		blit.srcOffsets[1] = { static_cast<int32_t>(Width), static_cast<int32_t>(Height), 1 };
		blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		blit.dstOffsets[1] = blit.srcOffsets[1];
		vkCmdBlitImage(cmd, HDR->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
		auto barrier = [&](uint32_t mip, VkImageLayout from, VkImageLayout to, VkAccessFlags2 srcAccess, VkAccessFlags2 dstAccess, VkPipelineStageFlags2 dstStage) {
			VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
			b.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
			b.srcAccessMask = srcAccess;
			b.dstStageMask = dstStage;
			b.dstAccessMask = dstAccess;
			b.oldLayout = from;
			b.newLayout = to;
			b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			b.image = dst->GetImage();
			b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, 1 };
			VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
			dep.imageMemoryBarrierCount = 1;
			dep.pImageMemoryBarriers = &b;
			vkCmdPipelineBarrier2(cmd, &dep);
		};
		int32_t w = static_cast<int32_t>(Width), h = static_cast<int32_t>(Height);
		for (uint32_t m = 1; m < mips; m++) {
			barrier(m - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT);
			VkImageBlit mb{};
			mb.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m - 1, 0, 1 };
			mb.srcOffsets[1] = { w, h, 1 };
			w = std::max(1, w / 2); h = std::max(1, h / 2);
			mb.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 };
			mb.dstOffsets[1] = { w, h, 1 };
			vkCmdBlitImage(cmd, dst->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &mb, VK_FILTER_LINEAR);
			barrier(m - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
				VK_ACCESS_2_TRANSFER_READ_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
		}
		barrier(mips - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
		dst->SetTrackedLayout(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

}
