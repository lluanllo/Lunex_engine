#include "stpch.h"
#include "Batches2D.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"

#include <algorithm>

namespace Lunex::VulkanScene {

	namespace {
		constexpr uint32_t kTextureSlots = 32;

		// Textures of the quads and glyphs of a batch (slot 0 and missing ones: white); null when the pool is full
		VkDescriptorSet TextureSet(SceneResources& r, FrameResources& fr, const Vulkan2DBatch& b) {
			const VkDevice dev = VulkanContext::Get().GetDevice();
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = fr.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &r.Pipelines.Set2DLayout;
			VkDescriptorSet set = VK_NULL_HANDLE;
			if (vkAllocateDescriptorSets(dev, &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			VkDescriptorImageInfo images[kTextureSlots];
			for (uint32_t i = 0; i < kTextureSlots; i++) {
				VulkanTexture2D* t = i < b.Textures.size() ? ToVulkan(b.Textures[i]) : nullptr;
				if (!t) t = r.White.get();
				images[i] = { t->GetDefaultSampler(), t->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			}
			VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, kTextureSlots, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, images, nullptr, nullptr };
			vkUpdateDescriptorSets(dev, 1, &write, 0, nullptr);
			return set;
		}
	}

	Packed2D Pack2D(const std::vector<Vulkan2DBatch>& batches, bool scene, bool overlay) {
		Packed2D p;
		p.Batches = &batches;
		for (const Vulkan2DBatch& b : batches) {
			p.Offsets.push_back(p.Vertices.size());
			if (!(b.DrawLayer == Vulkan2DBatch::Layer::Overlay ? overlay : scene)) continue;
			p.Vertices.insert(p.Vertices.end(), b.Quads.begin(), b.Quads.end());
			p.Vertices.insert(p.Vertices.end(), b.Circles.begin(), b.Circles.end());
			p.Vertices.insert(p.Vertices.end(), b.Lines.begin(), b.Lines.end());
			p.Vertices.insert(p.Vertices.end(), b.Texts.begin(), b.Texts.end());
			(b.DrawLayer == Vulkan2DBatch::Layer::Overlay ? p.HasOverlay : p.HasScene) = true;
		}
		return p;
	}

	void Draw2D(VkCommandBuffer cmd, SceneResources& r, FrameResources& fr, const Packed2D& packed, bool overlay,
		const glm::mat4* viewProjection, VulkanSceneRenderer::Statistics& stats) {
		if (!packed.Batches) return;
		ScenePipelines& pipes = r.Pipelines;
		const std::vector<Vulkan2DBatch>& batches = *packed.Batches;
		bool indicesBound = false;
		auto bindIndices = [&] {
			if (!indicesBound) { vkCmdBindIndexBuffer(cmd, r.QuadIndices.Handle, 0, VK_INDEX_TYPE_UINT32); indicesBound = true; }
		};
		for (size_t bi = 0; bi < batches.size(); bi++) {
			const Vulkan2DBatch& b = batches[bi];
			if ((b.DrawLayer == Vulkan2DBatch::Layer::Overlay) != overlay) continue;
			VkDeviceSize offset = packed.Offsets[bi];
			vkCmdPushConstants(cmd, pipes.Layout2D, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(glm::mat4), viewProjection ? viewProjection : &b.ViewProjection);
			const VkDescriptorSet textures = (b.QuadCount || b.TextCount) ? TextureSet(r, fr, b) : VK_NULL_HANDLE;
			// Quads and glyphs: textured, indexed as quads
			auto drawTextured = [&](Kind2D kind, uint32_t count) {
				if (!textures) return;
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Get2D(kind, overlay, b.Additive, b.DepthTest, b.DepthWrite));
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Layout2D, 0, 1, &textures, 0, nullptr);
				bindIndices();
				vkCmdBindVertexBuffers(cmd, 0, 1, &fr.Vertices2D.Buf.Handle, &offset);
				vkCmdDrawIndexed(cmd, std::min(count, kMaxQuads2D) * 6, 1, 0, 0, 0);
				stats.DrawCalls++;
			};
			if (b.QuadCount) {
				drawTextured(Kind2D::Quad, b.QuadCount);
				offset += b.Quads.size();
			}
			if (b.CircleCount) {
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Get2D(Kind2D::Circle, overlay, b.Additive, b.DepthTest, b.DepthWrite));
				bindIndices();
				vkCmdBindVertexBuffers(cmd, 0, 1, &fr.Vertices2D.Buf.Handle, &offset);
				vkCmdDrawIndexed(cmd, std::min(b.CircleCount, kMaxQuads2D) * 6, 1, 0, 0, 0);
				stats.DrawCalls++;
				offset += b.Circles.size();
			}
			if (b.LineVertexCount) {
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Get2D(Kind2D::Line, overlay, b.Additive, b.DepthTest, b.DepthWrite));
				if (pipes.WideLines) vkCmdSetLineWidth(cmd, std::clamp(b.LineWidth, 1.0f, 8.0f));
				vkCmdBindVertexBuffers(cmd, 0, 1, &fr.Vertices2D.Buf.Handle, &offset);
				vkCmdDraw(cmd, b.LineVertexCount, 1, 0, 0);
				stats.DrawCalls++;
				offset += b.Lines.size();
			}
			if (b.TextCount) drawTextured(Kind2D::Text, b.TextCount);
		}
	}

}
