#include "stpch.h"
#include "TraceShaders.h"

#include "Renderer/Shaders/ShaderSource.h"
#include "Log/Log.h"

#include <cstring>

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	std::string TracerSource(const char* file) { return ShaderSource::Load(std::string("vulkan/pathtracer/") + file); }

	std::vector<uint32_t> CompileStage(const std::string& source, shaderc_shader_kind kind, const std::string& name, const std::vector<const char*>& defines) {
		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
		options.SetOptimizationLevel(shaderc_optimization_level_performance);
		for (const char* d : defines) {   // NAME or NAME=VALUE
			if (const char* eq = std::strchr(d, '=')) options.AddMacroDefinition(std::string(d, eq), std::string(eq + 1));
			else options.AddMacroDefinition(d);
		}
		if (VulkanContext::Get().HasShaderClock()) options.AddMacroDefinition("PT_CLOCK");
		auto result = compiler.CompileGlslToSpv(source, kind, name.c_str(), options);
		if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
			LNX_LOG_ERROR("Path tracer shader {0}: {1}", name, result.GetErrorMessage());
			return {};
		}
		return { result.cbegin(), result.cend() };
	}

	VkShaderModule MakeModule(const std::vector<uint32_t>& spirv) {
		if (spirv.empty()) return VK_NULL_HANDLE;
		VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		info.codeSize = spirv.size() * 4;
		info.pCode = spirv.data();
		VkShaderModule m = VK_NULL_HANDLE;
		vkCreateShaderModule(VulkanContext::Get().GetDevice(), &info, nullptr, &m);
		return m;
	}

	VkPipeline CreateComputePipeline(const std::string& source, const char* name, VkPipelineLayout layout, const std::vector<const char*>& defines) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VkShaderModule mod = MakeModule(CompileStage(source, shaderc_compute_shader, name, defines));
		VkPipeline p = VK_NULL_HANDLE;
		if (!mod) return p;
		VkComputePipelineCreateInfo info{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		info.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main" };
		info.layout = layout;
		vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &info, nullptr, &p);
		vkDestroyShaderModule(dev, mod, nullptr);
		return p;
	}

}
