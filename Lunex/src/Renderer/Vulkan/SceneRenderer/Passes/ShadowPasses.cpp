#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	namespace {
		// clear = false: the atlas keeps what it holds (each tile drawn again clears itself)
		void BeginDepthPass(PassContext& pc, VulkanTexture2D* target, uint32_t size, bool clear) {
			target->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
			VkRenderingAttachmentInfo depth = Attachment(target, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, clear);
			depth.clearValue.depthStencil = { 1.0f, 0 };
			BeginPass(pc.Cmd, size, size, nullptr, 0, &depth);
			BindFrameSet(pc, pc.Pipelines().Layout);
		}
	}

	void SunShadow(PassContext& pc, const std::vector<DrawItem>& casters, const SunShadowFit& sun, bool enabled) {
		SceneResources& r = pc.Resources;
		if (enabled) {
			BeginDepthPass(pc, r.Shadow.get(), r.Shadow->GetWidth(), true);
			const uint32_t size = sun.CascadeSize;
			VkPipeline bound = VK_NULL_HANDLE;
			for (int c = 0; c < sun.Count; c++) {
				// Cascade c: tile (c % 2, c / 2) of the atlas
				SetViewport(pc.Cmd, static_cast<float>((c % 2) * size), static_cast<float>((c / 2) * size), size, size);
				for (const DrawItem& d : casters) {
					if (!sun.Touches(c, d.BoundsCenter, d.BoundsRadius)) continue;
					const VkPipeline pipeline = d.Skinned ? r.Pipelines.ShadowSkinnedPipe : r.Pipelines.ShadowPipe;
					if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
					PushDraw(pc, { d.Model, c, d.Entity, d.BoneOffset, d.Skinned ? 1 : 0 });   // Material = cascade
					DrawShadowGeometry(pc.Cmd, d, sun.Texel[c]);
					pc.Stats.ShadowDrawCalls++;
				}
			}
			vkCmdEndRendering(pc.Cmd);
		}
		r.Shadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}

	void LocalShadows(PassContext& pc, const std::vector<DrawItem>& casters, const LocalShadowLayout& layout, const LocalShadowWork& work) {
		SceneResources& r = pc.Resources;
		if (layout.Owners.empty() || !r.LocalShadow || !r.LocalShadowStatic) return;
		if (!r.Pipelines.ShadowLocalPipe) { r.LocalShadowTiles.Invalidate(); return; }
		const uint32_t tileSize = layout.TileSize;
		const uint32_t perRow = layout.AtlasSize / tileSize;
		auto corner = [&](uint32_t t) { return VkOffset2D{ static_cast<int32_t>((t % perRow) * tileSize), static_cast<int32_t>((t / perRow) * tileSize) }; };
		// Draws `tiles` into `target`, each cleared first unless it starts from a copy
		auto drawTiles = [&](VulkanTexture2D* target, const std::vector<LocalShadowWork::Tile>& tiles, bool clear) {
			if (tiles.empty()) return;
			BeginDepthPass(pc, target, layout.AtlasSize, false);
			VkPipeline bound = VK_NULL_HANDLE;
			for (const LocalShadowWork::Tile& tile : tiles) {
				const LocalShadowLayout::Owner& owner = layout.Owners[tile.Index];
				const VkOffset2D at = corner(tile.Index);
				SetViewport(pc.Cmd, static_cast<float>(at.x), static_cast<float>(at.y), tileSize, tileSize);
				if (clear) {
					VkClearAttachment c{ VK_IMAGE_ASPECT_DEPTH_BIT, 0, {} };
					c.clearValue.depthStencil = { 1.0f, 0 };
					const VkClearRect rect{ { at, { tileSize, tileSize } }, 0, 1 };
					vkCmdClearAttachments(pc.Cmd, 1, &c, 1, &rect);
				}
				for (uint32_t i : tile.Casters) {
					const DrawItem& d = casters[i];
					const VkPipeline pipeline = d.Skinned ? r.Pipelines.ShadowLocalSkinnedPipe : r.Pipelines.ShadowLocalPipe;
					if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
					PushDraw(pc, { d.Model, static_cast<int>(tile.Index), d.Entity, d.BoneOffset, d.Skinned ? 1 : 0 });
					// Texels at the caster's nearest side to the light
					const float distance = std::max(glm::length(d.BoundsCenter - owner.LightPos) - d.BoundsRadius, 0.05f);
					DrawShadowGeometry(pc.Cmd, d, owner.TexelSlope * distance);
					pc.Stats.ShadowDrawCalls++;
				}
			}
			vkCmdEndRendering(pc.Cmd);
		};

		// Still casters into the static atlas, then those tiles into the live one, then what moves over them
		drawTiles(r.LocalShadowStatic.get(), work.Static, true);
		if (!work.Copies.empty()) {
			r.LocalShadowStatic->Transition(pc.Cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			r.LocalShadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			std::vector<VkImageCopy> regions;
			regions.reserve(work.Copies.size());
			for (uint32_t t : work.Copies) {
				const VkOffset2D at = corner(t);
				VkImageCopy c{};
				c.srcSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 };
				c.dstSubresource = c.srcSubresource;
				c.srcOffset = c.dstOffset = { at.x, at.y, 0 };
				c.extent = { tileSize, tileSize, 1 };
				regions.push_back(c);
			}
			vkCmdCopyImage(pc.Cmd, r.LocalShadowStatic->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r.LocalShadow->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				static_cast<uint32_t>(regions.size()), regions.data());
		}
		drawTiles(r.LocalShadow.get(), work.Moving, false);
		r.LocalShadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}
}
