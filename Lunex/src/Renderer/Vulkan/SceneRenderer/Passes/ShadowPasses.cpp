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

		// The material of a caster with holes. `push` is that of the cascade or the tile
		void BindHoles(PassContext& pc, const DrawItem& d, PushData push) {
			const VkPipelineLayout layout = pc.Pipelines().Layout;
			vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &d.Textures, 0, nullptr);
			if (pc.Frame.GraphSet) vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 1, &pc.Frame.GraphSet, 1, &d.ParamsOffset);
			push.Entity = d.Material;
			PushDraw(pc, push);
		}
	}

	void SunShadow(PassContext& pc, const std::vector<DrawItem>& casters, const DrawLists& lists, const SunShadowFit& sun, bool enabled) {
		SceneResources& r = pc.Resources;
		if (enabled) {
			BeginDepthPass(pc, r.Shadow.get(), r.Shadow->GetWidth(), true);
			const uint32_t size = sun.CascadeSize;
			VkPipeline bound = VK_NULL_HANDLE;
			for (int c = 0; c < sun.Count; c++) {
				// Cascade c: tile (c % 2, c / 2) of the atlas
				SetViewport(pc.Cmd, static_cast<float>((c % 2) * size), static_cast<float>((c / 2) * size), size, size);
				PushData push{ glm::mat4(1.0f) };
				push.Material = c;   // Material = cascade
				PushDraw(pc, push);
				for (const DrawBatch& batch : lists.Sun[c]) {
					const DrawItem& d = casters[batch.Item];
					const VkPipeline pipeline = d.CutSun ? d.CutSun : d.Skinned ? r.Pipelines.ShadowSkinnedPipe : r.Pipelines.ShadowPipe;
					if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
					if (d.CutSun) BindHoles(pc, d, push);
					DrawShadowGeometry(pc, d, batch);
					if (batch.VoxelJob >= 0) { DrawShadowVoxels(pc, d, batch, r.Pipelines.ShadowVoxelPipe, push); bound = VK_NULL_HANDLE; }
					pc.Stats.ShadowDrawCalls++;
					pc.Stats.ShadowInstances += batch.Count;
				}
			}
			vkCmdEndRendering(pc.Cmd);
		}
		r.Shadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}

	void LocalShadows(PassContext& pc, const std::vector<DrawItem>& casters, const DrawLists& lists, const LocalShadowLayout& layout, const LocalShadowWork& work) {
		SceneResources& r = pc.Resources;
		if (layout.Owners.empty() || !r.LocalShadow || !r.LocalShadowStatic) return;
		if (!r.Pipelines.ShadowLocalPipe) { r.LocalShadowTiles.Invalidate(); return; }
		const uint32_t tileSize = layout.TileSize;
		const uint32_t perRow = layout.AtlasSize / tileSize;
		auto corner = [&](uint32_t t) { return VkOffset2D{ static_cast<int32_t>((t % perRow) * tileSize), static_cast<int32_t>((t / perRow) * tileSize) }; };
		// Draws `tiles` into `target`, each cleared first unless it starts from a copy
		auto drawTiles = [&](VulkanTexture2D* target, const std::vector<LocalShadowWork::Tile>& tiles,
			const std::vector<std::vector<DrawBatch>>& batches, bool clear) {
			if (tiles.empty()) return;
			BeginDepthPass(pc, target, layout.AtlasSize, false);
			VkPipeline bound = VK_NULL_HANDLE;
			for (size_t t = 0; t < tiles.size(); t++) {
				const LocalShadowWork::Tile& tile = tiles[t];
				const VkOffset2D at = corner(tile.Index);
				SetViewport(pc.Cmd, static_cast<float>(at.x), static_cast<float>(at.y), tileSize, tileSize);
				if (clear) {
					VkClearAttachment c{ VK_IMAGE_ASPECT_DEPTH_BIT, 0, {} };
					c.clearValue.depthStencil = { 1.0f, 0 };
					const VkClearRect rect{ { at, { tileSize, tileSize } }, 0, 1 };
					vkCmdClearAttachments(pc.Cmd, 1, &c, 1, &rect);
				}
				PushData push{ glm::mat4(1.0f) };
				push.Material = static_cast<int>(tile.Index);   // Material = local shadow tile
				PushDraw(pc, push);
				for (const DrawBatch& batch : batches[t]) {
					const DrawItem& d = casters[batch.Item];
					const VkPipeline pipeline = d.CutLocal ? d.CutLocal : d.Skinned ? r.Pipelines.ShadowLocalSkinnedPipe : r.Pipelines.ShadowLocalPipe;
					if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
					if (d.CutLocal) BindHoles(pc, d, push);
					DrawShadowGeometry(pc, d, batch);
					if (batch.VoxelJob >= 0) { DrawShadowVoxels(pc, d, batch, r.Pipelines.ShadowVoxelLocalPipe, push); bound = VK_NULL_HANDLE; }
					pc.Stats.ShadowDrawCalls++;
					pc.Stats.ShadowInstances += batch.Count;
				}
			}
			vkCmdEndRendering(pc.Cmd);
		};

		// Still casters into the static atlas, then those tiles into the live one, then what moves over them
		drawTiles(r.LocalShadowStatic.get(), work.Static, lists.StaticTiles, true);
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
		drawTiles(r.LocalShadow.get(), work.Moving, lists.MovingTiles, false);
		r.LocalShadow->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	}
}
