#include "stpch.h"
#include "RayTracingLibraries.h"

#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceShaders.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"

#include <cstdio>

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	namespace {
		VkRayTracingPipelineInterfaceCreateInfoKHR Interface() {
			VkRayTracingPipelineInterfaceCreateInfoKHR interface_{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_INTERFACE_CREATE_INFO_KHR };
			interface_.maxPipelineRayPayloadSize = kPayloadSize;
			interface_.maxPipelineRayHitAttributeSize = 8;
			return interface_;
		}
	}

	VkPipeline BuildBaseLibrary(int kind, bool count, VkPipelineLayout layout) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const VkRayTracingPipelineInterfaceCreateInfoKHR interface_ = Interface();
		std::vector<const char*> defines = { "PT_TRACE" };
		if (kind > 0) defines.push_back("REORDER");
		if (count) defines.push_back("PT_COUNT");
		auto with = [](std::vector<const char*> list, const char* more) { list.push_back(more); return list; };
		// Without reordering: in the rooms full of glass it is slower with it, and the compiler of the driver (NVIDIA
		// 610.78) falls in its own thread seconds later, in some builds always (null object, nvrtum64 + 0x26c0b1)
		std::vector<const char*> plain = { "PT_TRACE", "SPLIT" };
		if (count) plain.push_back("PT_COUNT");
		auto module = [](const char* file, shaderc_shader_kind kind_, const char* name, const std::vector<const char*>& d) { return MakeModule(CompileStage(TracerSource(file), kind_, name, d)); };
		VkShaderModule mods[kBaseGroups] = {
			module("rt/path.rgen", shaderc_raygen_shader, "pt.rgen", defines),
			module("rt/miss.rmiss", shaderc_miss_shader, "pt.rmiss", defines),
			module("rt/shadow.rmiss", shaderc_miss_shader, "pt_shadow.rmiss", defines),
			module("rt/cache.rgen", shaderc_raygen_shader, "pt_cache.rgen", defines),
			module("rt/caustics.rgen", shaderc_raygen_shader, "pt_caustics.rgen", defines),
			module("rt/direct.rgen", shaderc_raygen_shader, "pt_direct.rgen", defines),
			module("rt/reuse.rgen", shaderc_raygen_shader, "pt_reuse.rgen", defines),
			module("rt/split_path.rgen", shaderc_raygen_shader, "pt_first.rgen", plain),
			module("rt/split_path.rgen", shaderc_raygen_shader, "pt_next.rgen", with(with(defines, "SPLIT"), "SPLIT_NEXT")),
			module("rt/opacity.rgen", shaderc_raygen_shader, "pt_opacity.rgen", defines),
			module("rt/visible.rgen", shaderc_raygen_shader, "pt_visible.rgen", defines),
			module("rt/rest.rgen", shaderc_raygen_shader, "pt_rest.rgen", defines),
			module("rt/chain.rgen", shaderc_raygen_shader, "pt_chain.rgen", plain),
			module("rt/jobs.rgen", shaderc_raygen_shader, "pt_jobs.rgen", plain),
			module("rt/split_path.rgen", shaderc_raygen_shader, "pt_one.rgen", with(plain, "SPLIT_ONE")),
			module("rt/hit.rgen", shaderc_raygen_shader, "pt_hit.rgen", defines),
			module("rt/wave_jobs.rgen", shaderc_raygen_shader, "pt_wave_jobs.rgen", plain),
			module("rt/probe.rgen", shaderc_raygen_shader, "pt_probe.rgen", defines),
			module("rt/air.rgen", shaderc_raygen_shader, "pt_air.rgen", defines),
			module("rt/reflection.rgen", shaderc_raygen_shader, "pt_reflection.rgen", defines) };
		bool all = true;
		for (VkShaderModule mod : mods) all = all && mod;
		VkPipeline base = VK_NULL_HANDLE;
		if (all) {
			VkPipelineShaderStageCreateInfo stages[kBaseGroups];
			VkRayTracingShaderGroupCreateInfoKHR groups[kBaseGroups];
			for (uint32_t i = 0; i < kBaseGroups; i++) {
				stages[i] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, i == 0 || i >= 3 ? VK_SHADER_STAGE_RAYGEN_BIT_KHR : VK_SHADER_STAGE_MISS_BIT_KHR, mods[i], "main" };
				groups[i] = { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR };
				groups[i].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
				groups[i].generalShader = i;
				groups[i].closestHitShader = groups[i].anyHitShader = groups[i].intersectionShader = VK_SHADER_UNUSED_KHR;
			}
			VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
			info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | MicromapFlag();
			info.stageCount = kBaseGroups;
			info.pStages = stages;
			info.groupCount = kBaseGroups;
			info.pGroups = groups;
			info.maxPipelineRayRecursionDepth = 1;
			info.pLibraryInterface = &interface_;
			info.layout = layout;
			if (Ext.CreatePipelines(dev, VK_NULL_HANDLE, PipelineCache(), 1, &info, nullptr, &base) != VK_SUCCESS) base = VK_NULL_HANDLE;
		}
		for (VkShaderModule mod : mods) if (mod) vkDestroyShaderModule(dev, mod, nullptr);
		return base;
	}

	VkPipeline BuildMaterialLibrary(const MaterialJob& job, VkPipelineLayout layout) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		char name[48];
		snprintf(name, sizeof(name), "pt_%016llx", static_cast<unsigned long long>(job.Key));
		std::vector<VkPipelineShaderStageCreateInfo> stages;
		auto add = [&](shaderc_shader_kind kind, VkShaderStageFlagBits stage, const char* define, const char* suffix) -> uint32_t {
			std::vector<const char*> defines = { "PT_TRACE", define };
			if (job.Blended) defines.push_back("BLENDED");
			const bool decal = job.Decal && stage == VK_SHADER_STAGE_CALLABLE_BIT_KHR;
			if (decal) defines.push_back("DECAL");
			if (job.Derivatives && (decal || stage == VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR)) defines.push_back("DERIVATIVES");
			VkShaderModule mod = MakeModule(CompileStage(job.Source, kind, std::string(name) + suffix, defines));
			if (!mod) return VK_SHADER_UNUSED_KHR;
			stages.push_back({ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, stage, mod, "main" });
			return static_cast<uint32_t>(stages.size() - 1);
		};
		VkRayTracingShaderGroupCreateInfoKHR groups[3];
		for (auto& g : groups) {
			g = { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR };
			g.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
			g.generalShader = g.closestHitShader = g.anyHitShader = g.intersectionShader = VK_SHADER_UNUSED_KHR;
		}
		groups[2].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
		if (!job.OnlyCallable) groups[0].closestHitShader = add(shaderc_closesthit_shader, VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR, "STAGE_CHIT", ".rchit");
		if (job.AnyHit) groups[0].anyHitShader = add(shaderc_anyhit_shader, VK_SHADER_STAGE_ANY_HIT_BIT_KHR, "STAGE_AHIT", ".rahit");
		if (job.ShadowHit) groups[1].anyHitShader = add(shaderc_anyhit_shader, VK_SHADER_STAGE_ANY_HIT_BIT_KHR, "STAGE_SHADOW", ".shadow.rahit");
		groups[2].generalShader = add(shaderc_callable_shader, VK_SHADER_STAGE_CALLABLE_BIT_KHR, "STAGE_CALL", ".rcall");
		const bool ok = (job.OnlyCallable || groups[0].closestHitShader != VK_SHADER_UNUSED_KHR) && groups[2].generalShader != VK_SHADER_UNUSED_KHR;

		VkPipeline pipeline = VK_NULL_HANDLE;
		if (ok) {
			const VkRayTracingPipelineInterfaceCreateInfoKHR interface_ = Interface();
			VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
			info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | MicromapFlag();
			info.stageCount = static_cast<uint32_t>(stages.size());
			info.pStages = stages.data();
			info.groupCount = 3;
			info.pGroups = groups;
			info.maxPipelineRayRecursionDepth = 1;
			info.pLibraryInterface = &interface_;
			info.layout = layout;
			if (Ext.CreatePipelines(dev, VK_NULL_HANDLE, PipelineCache(), 1, &info, nullptr, &pipeline) != VK_SUCCESS) pipeline = VK_NULL_HANDLE;
		}
		for (auto& s : stages) vkDestroyShaderModule(dev, s.module, nullptr);
		return pipeline;
	}

	VkPipeline LinkLibraries(const std::vector<VkPipeline>& libs, VkPipelineLayout layout) {
		const VkRayTracingPipelineInterfaceCreateInfoKHR interface_ = Interface();
		VkPipelineLibraryCreateInfoKHR library{ VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR };
		library.libraryCount = static_cast<uint32_t>(libs.size());
		library.pLibraries = libs.data();
		VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
		info.flags = MicromapFlag();
		info.maxPipelineRayRecursionDepth = 1;
		info.pLibraryInfo = &library;
		info.pLibraryInterface = &interface_;
		info.layout = layout;
		VkPipeline pipeline = VK_NULL_HANDLE;
		if (Ext.CreatePipelines(VulkanContext::Get().GetDevice(), VK_NULL_HANDLE, PipelineCache(), 1, &info, nullptr, &pipeline) != VK_SUCCESS) return VK_NULL_HANDLE;
		return pipeline;
	}

}
