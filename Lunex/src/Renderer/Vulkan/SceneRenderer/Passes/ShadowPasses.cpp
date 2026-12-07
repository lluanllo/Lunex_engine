#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	namespace {
		void BeginDepthPass(PassContext& pc, VulkanTexture2D* target, uint32_t size) {
			target->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
			VkRenderingAttachmentInfo depth = Attachment(target, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, true);
			depth.clearValue.depthStencil = { 1.0f, 0 };
			BeginPass(pc.Cmd, size, size, nullptr, 0, &depth);
			BindFrameSet(pc, pc.Pipelines().Layout);
		}
	}

	void SunShadow(PassContext& pc, const std::vector<DrawItem>& casters, const SunShadowFit& sun, bool enabled) {
		SceneResources& r = pc.Resources;
		if (enabled) {
			BeginDepthPass(pc, r.Shadow.get(), kShadowSize);
			VkPipeline bound = VK_NULL_HANDLE;
			for (int c = 0; c < sun.Count; c++) {
				// Cascade c: tile (c % 2, c / 2) of the atlas
				SetViewport(pc.Cmd, static_cast<float>((c % 2) * kSunCascadeSize), static_cast<float>((c / 2) * kSunCascadeSize), kSunCascadeSize, kSunCascadeSize);
				for (const DrawItem& d : casters) {
					if (!sun.Touches(c, d.BoundsCenter, d.BoundsRadius)) continue;
					const VkPipeline pipeline = d.Skinned ? r.Pipelines.ShadowSkinnedPipe : r.Pipelines.ShadowPipe;
					if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
					PushDraw(pc, { d.Model, c, d.Entity, d.BoneOffset, d.Skinned ? 1 : 0 });   // Material = cascade
					DrawGeometry(pc.Cmd, d);
					pc.Stats.ShadowDrawCalls++;
				}
			}
			vkCmdEndRendering(pc.Cmd);
		}
		r.Shadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}

	void LocalShadows(PassContext& pc, const std::vector<DrawItem>& casters, const LocalShadowLayout& layout) {
		SceneResources& r = pc.Resources;
		if (layout.Owners.empty() || !r.LocalShadow || !r.Pipelines.ShadowLocalPipe) return;
		BeginDepthPass(pc, r.LocalShadow.get(), kLocalShadowSize);
		const uint32_t tileSize = layout.TileSize;
		const uint32_t perRow = kLocalShadowSize / tileSize;
		for (uint32_t t = 0; t < layout.Owners.size(); t++) {
			SetViewport(pc.Cmd, static_cast<float>((t % perRow) * tileSize), static_cast<float>((t / perRow) * tileSize), tileSize, tileSize);
			const LocalShadowLayout::Owner& tile = layout.Owners[t];
			VkPipeline bound = VK_NULL_HANDLE;
			for (const DrawItem& d : casters) {
				if (glm::length(d.BoundsCenter - tile.LightPos) - d.BoundsRadius > tile.Range) continue;
				// The mesh that carries the light (a bulb, an emissive cube) does not block it
				if (d.Entity == tile.Entity) continue;
				const VkPipeline pipeline = d.Skinned ? r.Pipelines.ShadowLocalSkinnedPipe : r.Pipelines.ShadowLocalPipe;
				if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
				PushDraw(pc, { d.Model, static_cast<int>(t), d.Entity, d.BoneOffset, d.Skinned ? 1 : 0 });
				DrawGeometry(pc.Cmd, d);
				pc.Stats.ShadowDrawCalls++;
			}
		}
		vkCmdEndRendering(pc.Cmd);
		r.LocalShadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}

}
