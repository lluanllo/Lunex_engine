#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>
#include <cmath>

// Effects of the camera's lens on the HDR image: depth of field, bloom and lens flare
namespace Lunex::VulkanScene::Passes {

	void DepthOfField(PassContext& pc, bool lensResolved) {
		const VulkanRenderView& view = pc.View;
		ViewTargets& vt = pc.Targets;
		const VkCommandBuffer cmd = pc.Cmd;
		const uint32_t W = pc.Width(), H = pc.Height();
		const bool perspective = view.Projection[3][3] < 0.5f;
		if (view.LensRadius > 0.0f && view.PostProcess && pc.Pipelines().DofPipe && W >= 16 && H >= 16 && perspective && !lensResolved) {
			if (!vt.Blur) vt.Blur = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA16F));
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			BeginColorPass(cmd, vt.Blur.get(), true);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().DofPipe);
			BindPostSet(pc, PostSet(pc, vt.HDR.get(), vt.Depth.get()));
			const float A = view.Projection[2][2], B = view.Projection[3][2];
			const float nearZ = B / (A - 1.0f), farZ = B / (A + 1.0f);
			PushPost(pc, { glm::vec4(1.0f / W, 1.0f / H, std::max(view.LensFocus, 0.01f), view.LensRadius),
				glm::vec4(nearZ, farZ, 0.5f * static_cast<float>(H) * std::abs(view.Projection[1][1]), static_cast<float>(H) * 0.03f),
				glm::vec4(VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f), glm::ivec4(view.LensBlades, 0, 0, 0) });
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
			std::swap(vt.HDR, vt.Blur);
		}
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

	namespace {
		// From the downsampled lights (before the upsample spreads them)
		void LensFlare(PassContext& pc, const PostProcessConfig& pp) {
			ViewTargets& vt = pc.Targets;
			const uint32_t W = pc.Width(), H = pc.Height();
			if (!vt.Flare) vt.Flare = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(std::max(1u, W / 2), std::max(1u, H / 2), RHI::TextureFormat::RGBA16F));
			VulkanTexture2D* src = vt.Bloom[std::min<size_t>(4, vt.Bloom.size() - 1)].get();   // blurred: soft ghosts
			BeginColorPass(pc.Cmd, vt.Flare.get(), true);
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().FlarePipe);
			BindPostSet(pc, PostSet(pc, src, nullptr));
			PushPost(pc, { glm::vec4(static_cast<float>(std::clamp(pp.LensFlareGhosts, 0, 12)), pp.LensFlareHalo, pp.LensFlareDistortion, pp.LensFlareStreaks),
				glm::vec4(static_cast<float>(W) / H, 1.0f / src->GetWidth(), 1.0f / src->GetHeight(), 0.0f), {}, glm::ivec4(0) });
			DrawFullscreen(pc.Cmd);
			vkCmdEndRendering(pc.Cmd);
			vt.Flare->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
	}

	BloomResult Bloom(PassContext& pc) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const VulkanRenderView& view = pc.View;
		const uint32_t W = pc.Width(), H = pc.Height();
		BloomResult result;
		result.Flare = view.PostProcess && pp.EnableLensFlare && pp.LensFlareIntensity > 0.0f && pc.Pipelines().FlarePipe && W >= 64 && H >= 64;
		result.Visible = view.PostProcess && pp.EnableBloom;
		result.Chain = (result.Visible || result.Flare) && W >= 16 && H >= 16;   // the flare reads the bloom chain
		if (!result.Chain) return result;

		ViewTargets& vt = pc.Targets;
		const VkCommandBuffer cmd = pc.Cmd;
		const int levels = std::clamp(pp.BloomMipLevels, 2, 8);
		vt.EnsureBloom(levels);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().BloomDownPipe);
		for (int i = 0; i < levels; i++) {
			VulkanTexture2D* src = i == 0 ? vt.HDR.get() : vt.Bloom[i - 1].get();
			VulkanTexture2D* dst = vt.Bloom[i].get();
			dst->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			VkRenderingAttachmentInfo a = Attachment(dst, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false);
			a.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
			BeginPass(cmd, dst->GetWidth(), dst->GetHeight(), &a, 1, nullptr);
			BindPostSet(pc, PostSet(pc, src, nullptr));
			// First level: threshold (and the emission-only source)
			PushPost(pc, { glm::vec4(1.0f / src->GetWidth(), 1.0f / src->GetHeight(), pp.BloomThreshold, 0.0f), {}, {},
				glm::ivec4(i == 0 ? 1 : 0, i == 0 && pp.BloomSource == 1 ? 1 : 0, 0, 0) });
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			dst->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
		if (result.Flare) LensFlare(pc, pp);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().BloomUpPipe);
		for (int i = levels - 1; i > 0; i--) {
			VulkanTexture2D* src = vt.Bloom[i].get();
			VulkanTexture2D* dst = vt.Bloom[i - 1].get();
			BeginColorPass(cmd, dst, false);
			BindPostSet(pc, PostSet(pc, src, nullptr));
			PushPost(pc, { glm::vec4(1.0f / src->GetWidth(), 1.0f / src->GetHeight(), std::max(pp.BloomRadius, 0.1f), 0.0f), {}, {}, glm::ivec4(0) });
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			dst->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
		return result;
	}

}
