#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	namespace {
		// The motion of every pixel (the sky's too) for DLSS
		bool MotionVectors(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj) {
			ViewTargets& vt = pc.Targets;
			const VkCommandBuffer cmd = pc.Cmd;
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			vt.Velocity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			const VkDescriptorSet set = MotionSet(pc, vt.HDR.get(), nullptr);
			if (!set || !pc.Pipelines().UpscaleMotionPipe) return false;
			BeginColorPass(cmd, vt.Upscale.Motion.get(), false);
			BindMotion(pc, pc.Pipelines().UpscaleMotionPipe, set, MotionPush(viewProj, prevViewProj, true));
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			vt.Upscale.Motion->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			return true;
		}

		bool UpscaleDlss(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, const RenderResolution& res, const glm::vec2& clipJitter) {
			ViewTargets& vt = pc.Targets;
			const VkCommandBuffer cmd = pc.Cmd;
			if (!MotionVectors(pc, viewProj, prevViewProj) ||
				!vt.Dlss.Ensure(cmd, vt.RenderWidth, vt.RenderHeight, vt.OutputWidth, vt.OutputHeight, res.Quality, res.Model)) return false;
			vt.Upscale.HDR->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
			RHI::Vk::Ngx::DlssInputs in;
			using RHI::Vk::Ngx::DlssImage;
			in.Color = DlssImage::Of(*vt.HDR);
			in.Depth = DlssImage::Of(*vt.Depth);
			in.Motion = DlssImage::Of(*vt.Upscale.Motion);
			in.Output = DlssImage::Of(*vt.Upscale.HDR);
			const glm::vec2 jitter = JitterInPixels(clipJitter, vt.RenderWidth, vt.RenderHeight);
			in.JitterX = jitter.x;
			in.JitterY = jitter.y;
			// Velocity = this frame's uv - last frame's; the upscaler wants pixels towards last frame
			in.MotionScaleX = -static_cast<float>(vt.RenderWidth);
			in.MotionScaleY = -static_cast<float>(vt.RenderHeight);
			in.Reset = !vt.UpscaleValid;
			return vt.Dlss.Evaluate(cmd, in);
		}

		// The engine's own (post/upscale_temporal.frag)
		bool UpscaleTemporal(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, const glm::vec2& clipJitter) {
			ViewTargets& vt = pc.Targets;
			const VkCommandBuffer cmd = pc.Cmd;
			for (auto* t : { &vt.HDR, &vt.Velocity, &vt.Depth, &vt.Upscale.History }) (*t)->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			const VkDescriptorSet set = MotionSet(pc, vt.HDR.get(), vt.Upscale.History.get());
			if (!set || !pc.Pipelines().UpscaleTemporalPipe) return false;
			VkRenderingAttachmentInfo colors[2];
			VulkanTexture2D* images[2] = { vt.Upscale.HDR.get(), vt.Upscale.Next.get() };
			for (int i = 0; i < 2; i++) {
				images[i]->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
				colors[i] = Attachment(images[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false);
				colors[i].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
			}
			BeginPass(cmd, vt.OutputWidth, vt.OutputHeight, colors, 2, nullptr);
			PostMatrixPush push = MotionPush(viewProj, prevViewProj, true);
			push.P.A = glm::vec4(clipJitter * 0.5f, static_cast<float>(vt.OutputWidth) / static_cast<float>(vt.RenderWidth), 0.0f);
			push.P.Flags.z = vt.UpscaleValid ? 1 : 0;
			BindMotion(pc, pc.Pipelines().UpscaleTemporalPipe, set, push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			std::swap(vt.Upscale.History, vt.Upscale.Next);
			return true;
		}

		// Without the upscaler (it failed): a filtered copy, so the view still shows the scene
		void StretchCopy(VkCommandBuffer cmd, VulkanTexture2D& src, VulkanTexture2D& dst) {
			src.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			dst.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			VkImageBlit blit{};
			blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
			blit.srcOffsets[1] = { static_cast<int32_t>(src.GetWidth()), static_cast<int32_t>(src.GetHeight()), 1 };
			blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
			blit.dstOffsets[1] = { static_cast<int32_t>(dst.GetWidth()), static_cast<int32_t>(dst.GetHeight()), 1 };
			vkCmdBlitImage(cmd, src.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
		}

		// Depth, entities and velocity at the view's size (post/upscale_attributes.frag)
		void UpscaleAttributes(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, const glm::vec2& clipJitter) {
			ViewTargets& vt = pc.Targets;
			const VkCommandBuffer cmd = pc.Cmd;
			vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			const VkDescriptorSet set = MotionSet(pc, vt.Velocity.get(), vt.Entity.get());
			vt.Upscale.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			vt.Upscale.Velocity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			vt.Upscale.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
			VkRenderingAttachmentInfo colors[2] = {
				Attachment(vt.Upscale.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
				Attachment(vt.Upscale.Velocity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			};
			VkRenderingAttachmentInfo depth = Attachment(vt.Upscale.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, false);
			colors[0].loadOp = colors[1].loadOp = depth.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;   // every pixel written
			BeginPass(cmd, vt.OutputWidth, vt.OutputHeight, colors, 2, &depth);
			if (set && pc.Pipelines().UpscaleAttributesPipe) {
				PostMatrixPush push = MotionPush(viewProj, prevViewProj, true);
				push.P.A = glm::vec4(clipJitter * 0.5f, 0.0f, 0.0f);   // the scene's offset, in uv
				BindMotion(pc, pc.Pipelines().UpscaleAttributesPipe, set, push);
				DrawFullscreen(cmd);
			}
			vkCmdEndRendering(cmd);
			// The scene's images go back to how the next frame's G-buffer pass expects them
			vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			vt.Velocity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		}
	}

	void Upscale(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, const RenderResolution& res, const glm::vec2& clipJitter) {
		ViewTargets& vt = pc.Targets;
		if (res.Method == Upscaler::None) {
			vt.UpscaleValid = false;
			return;
		}
		const VkCommandBuffer cmd = pc.Cmd;
		vt.EnsureUpscaleImages(res.Method);
		const bool upscaled = res.Method == Upscaler::Dlss ? UpscaleDlss(pc, viewProj, prevViewProj, res, clipJitter)
			: UpscaleTemporal(pc, viewProj, prevViewProj, clipJitter);
		if (!upscaled) StretchCopy(cmd, *vt.HDR, *vt.Upscale.HDR);
		vt.UpscaleValid = upscaled;
		vt.Upscale.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		if (vt.Upscales()) UpscaleAttributes(pc, viewProj, prevViewProj, clipJitter);
		else vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		vt.SwapToOutput();
	}

}
