#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>

namespace Lunex::VulkanScene::Passes {

	void TemporalAA(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool active) {
		const ScenePipelines& pipes = pc.Pipelines();
		ViewTargets& vt = pc.Targets;
		const uint32_t W = pc.Width(), H = pc.Height();
		if (!active || !pipes.TemporalPipe || W < 16 || H < 16) {
			vt.TemporalValid = false;   // the history would be stale when it comes back
			return;
		}
		const VkCommandBuffer cmd = pc.Cmd;
		if (!vt.Blur) vt.Blur = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA16F));
		if (!vt.TemporalHistory) {
			vt.TemporalHistory = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA16F));
			vt.TemporalValid = false;
		}
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Velocity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.TemporalHistory->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const VkDescriptorSet set = MotionSet(pc, vt.HDR.get(), vt.TemporalHistory.get());
		if (!set) {
			vt.TemporalValid = false;
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
			return;
		}
		// The history is read and rewritten: the result goes to Blur (this frame) and TemporalNext (the next one's history)
		if (!vt.TemporalNext) vt.TemporalNext = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA16F));
		vt.Blur->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.TemporalNext->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.Blur.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			Attachment(vt.TemporalNext.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
		};
		colors[0].loadOp = colors[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		BeginPass(cmd, W, H, colors, 2, nullptr);
		PostMatrixPush push = MotionPush(viewProj, prevViewProj, true);
		push.P.A = glm::vec4(1.0f / W, 1.0f / H, std::clamp(PostProcessRenderer::GetConfig().TemporalBlend, 0.02f, 1.0f), 0.0f);
		push.P.Flags.z = vt.TemporalValid ? 1 : 0;
		BindMotion(pc, pipes.TemporalPipe, set, push);
		DrawFullscreen(cmd);
		vkCmdEndRendering(cmd);
		std::swap(vt.HDR, vt.Blur);
		std::swap(vt.TemporalHistory, vt.TemporalNext);
		vt.TemporalValid = true;
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

}
