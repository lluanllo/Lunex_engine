#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/Style/StyleFrame.h"
#include "Renderer/Texture.h"
#include "Renderer/Vulkan/SceneRenderer/Previews/ImageTransfer.h"

namespace Lunex::VulkanScene {

	void UploadStyle(SceneResources& r, FrameResources& fr, const StyleFrame& style) {
		constexpr VkDeviceSize size = sizeof(StyleStage::Values);
		fr.Style.Ensure(size * (1 + StyleFrame::kMaxEffects), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
		uint8_t* const to = static_cast<uint8_t*>(fr.Style.Buf.Memory.Mapped);
		std::memcpy(to, style.Lighting.Values.data(), size);
		for (size_t i = 0; i < style.Effects.size(); i++) std::memcpy(to + size * (i + 1), style.Effects[i].Values.data(), size);
	}

	VkDescriptorImageInfo StyleTexture(const SceneResources& r, const StyleStage& stage, int slot) {
		auto* texture = stage.Textures[slot] ? dynamic_cast<VulkanTexture2D*>(stage.Textures[slot]->GetRHITexture()) : nullptr;
		if (!texture || !texture->GetImage()) texture = r.White.get();
		return { VulkanContext::Get().GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT), texture->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	}

	namespace {
		VkDescriptorSet EffectSet(const PassContext& pc, const StyleStage& stage, size_t index, VulkanTexture2D& color) {
			auto& ctx = VulkanContext::Get();
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pc.Pipelines().StyleSetLayout;
			VkDescriptorSet set = VK_NULL_HANDLE;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			constexpr VkDeviceSize size = sizeof(StyleStage::Values);
			const VkDescriptorBufferInfo values{ pc.Frame.Style.Buf.Handle, size * (index + 1), size };
			const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			constexpr VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			const ViewTargets& vt = pc.Targets;
			VkDescriptorImageInfo images[7] = { { linear, color.GetView(), read }, { nearest, vt.Depth->GetView(), read }, { nearest, vt.NormalRough->GetView(), read } };
			for (int i = 0; i < ShaderCode::kMaxTextures; i++) images[3 + i] = StyleTexture(pc.Resources, stage, i);
			VkWriteDescriptorSet writes[8];
			writes[0] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &values, nullptr };
			for (uint32_t i = 0; i < 7; i++) writes[i + 1] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i + 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
			vkUpdateDescriptorSets(ctx.GetDevice(), 8, writes, 0, nullptr);
			return set;
		}

		// Each effect of one kind: from `source()` to `target(is it the last one)`, then `done()`
		template<typename Source, typename Target, typename Done>
		void RunEffects(PassContext& pc, const StyleFrame& style, bool hdr, Source&& source, Target&& target, Done&& done) {
			ViewTargets& vt = pc.Targets;
			size_t last = 0;
			for (size_t i = 0; i < style.Effects.size(); i++) if (style.Effects[i].Code->Hdr == hdr) last = i;
			vt.Depth->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			vt.NormalRough->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			for (size_t i = 0; i < style.Effects.size(); i++) {
				const StyleStage& stage = style.Effects[i];
				if (stage.Code->Hdr != hdr) continue;
				VkPipeline pipeline = pc.Pipelines().GetEffect(*stage.Code);
				VulkanTexture2D& from = source();
				from.Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
				const VkDescriptorSet set = pipeline ? EffectSet(pc, stage, i, from) : VK_NULL_HANDLE;
				VulkanTexture2D& to = target(i == last);
				if (!set) { CopyImage(pc.Cmd, from, to, pc.Width(), pc.Height()); done(); continue; }
				BeginColorPass(pc.Cmd, &to, false);
				vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
				vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().StyleLayout, 0, 1, &set, 0, nullptr);
				DrawFullscreen(pc.Cmd);
				vkCmdEndRendering(pc.Cmd);
				to.Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
				done();
			}
			vt.Depth->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		}
	}

	void Passes::StyleBeforeToneMapping(PassContext& pc, const StyleFrame& style) {
		if (!pc.View.PostProcess || !style.Has(true)) return;
		ViewTargets& vt = pc.Targets;
		vt.EnsureBlur();
		RunEffects(pc, style, true, [&]() -> VulkanTexture2D& { return *vt.HDR; }, [&](bool) -> VulkanTexture2D& { return *vt.EnsureBlur(); }, [&] { std::swap(vt.HDR, vt.Blur); });
	}

	void Passes::StyleAfterToneMapping(PassContext& pc, const StyleFrame& style, bool toOutput) {
		ViewTargets& vt = pc.Targets;
		RunEffects(pc, style, false, [&]() -> VulkanTexture2D& { return *vt.ToneMapped; }, [&](bool last) -> VulkanTexture2D& {
			if (last && toOutput) return *vt.Output;
			if (!vt.Styled) vt.Styled = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(pc.Width(), pc.Height(), RHI::TextureFormat::RGBA8));
			return *vt.Styled;
		}, [&] { if (vt.Styled) std::swap(vt.ToneMapped, vt.Styled); });
	}

}
