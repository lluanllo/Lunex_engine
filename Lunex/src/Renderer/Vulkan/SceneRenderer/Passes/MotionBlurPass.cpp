#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>

namespace Lunex::VulkanScene::Passes {

	namespace {
		constexpr float kLongestBlur = 0.06f;   // of the screen: a camera cut does not smear the whole frame
	}

	void MotionBlur(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool meshMotion) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const ScenePipelines& pipes = pc.Pipelines();
		const uint32_t W = pc.Width(), H = pc.Height();
		if (!pc.View.PostProcess || !pp.EnableMotionBlur || pp.MotionBlurShutter <= 0.0f || !pipes.MotionBlurPipe || W < 16 || H < 16) return;
		if (!meshMotion && viewProj == prevViewProj) return;   // only the camera could move, and it did not

		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		if (!vt.Blur) vt.Blur = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA16F));
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Velocity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		if (const VkDescriptorSet set = MotionSet(pc, vt.HDR.get(), nullptr)) {
			BeginColorPass(cmd, vt.Blur.get(), false);
			PostMatrixPush push = MotionPush(viewProj, prevViewProj, meshMotion);
			push.P.A = glm::vec4(1.0f / W, 1.0f / H, std::min(pp.MotionBlurShutter, 1.0f), kLongestBlur);
			push.P.Flags.x = std::clamp(pp.MotionBlurSamples, 2, 64);
			BindMotion(pc, pipes.MotionBlurPipe, set, push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			std::swap(vt.HDR, vt.Blur);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

}
