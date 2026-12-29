#include "stpch.h"
#include "TracerPipelines.h"

#include "Renderer/Vulkan/PathTracer/Core/TraceShaders.h"
#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"

#include <vector>

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	void TracerPipelines::CreateLayouts() {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const VkShaderStageFlags stages = VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR |
			VK_SHADER_STAGE_ANY_HIT_BIT_KHR | VK_SHADER_STAGE_CALLABLE_BIT_KHR | VK_SHADER_STAGE_COMPUTE_BIT;
		{
			VkDescriptorSetLayoutBinding b[37] = {};
			auto set = [&](uint32_t i, VkDescriptorType type, uint32_t count = 1) { b[i].binding = i; b[i].descriptorType = type; b[i].descriptorCount = count; b[i].stageFlags = stages; };
			set(0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR);
			for (uint32_t i : { 1u, 2u, 3u, 4u, 5u, 7u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u, 24u, 25u, 26u, 27u, 29u, 32u, 33u, 35u }) set(i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
			set(6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
			set(8, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kImageSlots);
			set(9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kImageSlots);
			set(28, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);   // local volumes: the 3D atlas of their media
			set(30, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);   // clouds: all around, and their shadow
			set(31, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
			set(34, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);   // shadow of the smoke
			set(36, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kGasImages);
			VkDescriptorSetLayoutCreateInfo info{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			info.bindingCount = 37;
			info.pBindings = b;
			vkCreateDescriptorSetLayout(dev, &info, nullptr, &Set0Layout);
		}
		{
			VkDescriptorSetLayoutBinding b{};
			b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			b.descriptorCount = kMaxTextures;
			b.stageFlags = stages;
			const VkDescriptorBindingFlags flags = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
			VkDescriptorSetLayoutBindingFlagsCreateInfo bf{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
			bf.bindingCount = 1;
			bf.pBindingFlags = &flags;
			VkDescriptorSetLayoutCreateInfo info{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			info.pNext = &bf;
			info.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
			info.bindingCount = 1;
			info.pBindings = &b;
			vkCreateDescriptorSetLayout(dev, &info, nullptr, &Set1Layout);
		}
		{
			const VkDescriptorSetLayout layouts[2] = { Set0Layout, Set1Layout };
			const VkPushConstantRange push[2] = { { VK_SHADER_STAGE_COMPUTE_BIT, 0, 32 }, { VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, 16 } };
			VkPipelineLayoutCreateInfo info{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
			info.setLayoutCount = 2;
			info.pSetLayouts = layouts;
			info.pushConstantRangeCount = 2;
			info.pPushConstantRanges = push;
			vkCreatePipelineLayout(dev, &info, nullptr, &Layout);
			VkPushConstantRange skin{ VK_SHADER_STAGE_COMPUTE_BIT, 0, 96 };
			VkPipelineLayoutCreateInfo si{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
			si.pushConstantRangeCount = 1;
			si.pPushConstantRanges = &skin;
			vkCreatePipelineLayout(dev, &si, nullptr, &SkinLayout);
		}
	}

	bool TracerPipelines::CreatePipelines() {
		auto compute = [&](const char* file, const char* name, VkPipelineLayout layout, const std::vector<const char*>& defines = {}) {
			return CreateComputePipeline(TracerSource(file), name, layout, defines);
		};
		SkinPipe = compute("geometry/skin.comp", "pt_skin.comp", SkinLayout);
		WindPipe = compute("geometry/wind.comp", "pt_wind.comp", SkinLayout);
		TemporalPipe = compute("denoise/temporal.comp", "pt_temporal.comp", Layout);
		CompositePipe = compute("output/composite.comp", "pt_composite.comp", Layout);
		DetectPipe = compute("denoise/detect.comp", "pt_detect.comp", Layout);
		Detect2Pipe = compute("denoise/v2/detect.comp", "pt_detect2.comp", Layout);
		DetectSumPipe = compute("denoise/v2/detect_sum.comp", "pt_detect_sum.comp", Layout);
		Temporal2Pipe = compute("denoise/v2/temporal.comp", "pt_temporal2.comp", Layout);
		Direct2Pipe = compute("denoise/v2/direct.comp", "pt_direct2.comp", Layout);
		{
			const char* borders[4] = { "BORDER=1", "BORDER=2", "BORDER=4", "BORDER=0" };
			for (int i = 0; i < 4; i++) Atrous2Pipe[i] = compute("denoise/v2/atrous.comp", "pt_atrous2.comp", Layout, { borders[i] });
		}
		DetectTilesPipe = compute("denoise/detect_tiles.comp", "pt_detect_tiles.comp", Layout);
		AtrousPipe = compute("denoise/atrous.comp", "pt_atrous.comp", Layout);
		{
			// Compute passes that trace (inline)
			auto inline_ = [&](const char* file, const char* name, std::vector<const char*> defines = {}) {
				defines.insert(defines.begin(), { "PT_TRACE", "NO_TRACE" });
				return compute(file, name, Layout, defines);
			};
			ProbePipe = inline_("wavefront/probe.comp", "pt_probe.comp");
			BouncePipe = inline_("wavefront/bounce.comp", "pt_bounce.comp");
			BounceMorePipe = inline_("wavefront/bounce.comp", "pt_bounce_more.comp", { "MORE" });
			BounceWavePipe = inline_("wavefront/bounce.comp", "pt_bounce_wave.comp", { "WAVE" });
			ShadeHitPipe = inline_("wavefront/shade_hit.comp", "pt_shade_hit.comp");
			SplitArgsPipe = inline_("wavefront/args.comp", "pt_args.comp");
			for (int i = 0; i < 4; i++) {   // packed records | nothing behind glass or in mirrors
				std::vector<const char*> variant;
				if (i & 1) variant.push_back("PACKED");
				if (i & 2) variant.push_back("NOCHAIN");
				ShadeVariants[i] = inline_("wavefront/shade.comp", "pt_shade.comp", variant);
			}
			ShadePipe = ShadeVariants[0] && ShadeVariants[1] && ShadeVariants[2] && ShadeVariants[3] ? ShadeVariants[0] : VK_NULL_HANDLE;
			FinishPipe = inline_("wavefront/finish.comp", "pt_finish.comp");
		}
		DirectPipe = compute("denoise/direct.comp", "pt_direct.comp", Layout);
		ResolvePipe = compute("output/resolve.comp", "pt_resolve.comp", Layout);
		ReconstructGuidesPipe = compute("dlss/guides.comp", "pt_dlss_guides.comp", Layout);
		ReconstructFinishPipe = compute("dlss/finish.comp", "pt_dlss_finish.comp", Layout);
		CachePipe = compute("cache/resolve.comp", "pt_cache.comp", Layout);
		if (!CachePipe) return false;
		return SkinPipe && CompositePipe && DetectPipe && DetectTilesPipe && TemporalPipe && AtrousPipe && DirectPipe && ResolvePipe;
	}

}
