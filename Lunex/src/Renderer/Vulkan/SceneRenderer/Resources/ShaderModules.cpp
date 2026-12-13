#include "stpch.h"
#include "ShaderModules.h"

#include "Renderer/Shaders/ShaderSource.h"
#include "Renderer/Shaders/SpirvCache.h"
#include "Log/Log.h"

#include <shaderc/shaderc.hpp>

namespace Lunex::VulkanScene {

	namespace {
		std::vector<uint32_t> Compile(const std::string& source, ShaderStage stage, const char* name,
			const std::vector<const char*>& defines, bool quiet) {
			const shaderc_shader_kind kind = stage == ShaderStage::Vertex ? shaderc_vertex_shader : stage == ShaderStage::Compute ? shaderc_compute_shader : shaderc_fragment_shader;
			std::vector<std::string> flags = { "raster", "vulkan1.3", "performance" };
			for (const char* d : defines) flags.emplace_back(d);
			const std::string key = SpirvCache::Key(source, static_cast<int>(kind), flags);
			std::vector<uint32_t> spirv;
			if (SpirvCache::Load(key, spirv)) return spirv;

			shaderc::Compiler compiler;
			shaderc::CompileOptions options;
			options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
			options.SetOptimizationLevel(shaderc_optimization_level_performance);
			for (const char* d : defines) options.AddMacroDefinition(d);
			auto result = compiler.CompileGlslToSpv(source, kind, name, options);
			if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
				if (!quiet) LNX_LOG_ERROR("Vulkan scene shader {0}: {1}", name, result.GetErrorMessage());
				else LNX_LOG_WARN("Vulkan graph shader {0}: {1}", name, result.GetErrorMessage());
				return {};
			}
			spirv.assign(result.cbegin(), result.cend());
			SpirvCache::Store(key, spirv);
			return spirv;
		}
	}

	std::string RasterShaderSource(const char* file) { return ShaderSource::Load(std::string("vulkan/raster/") + file); }

	VkShaderModule CompileModule(const std::string& source, ShaderStage stage, const char* name,
		const std::vector<const char*>& defines, bool quiet) {
		const std::vector<uint32_t> spirv = Compile(source, stage, name, defines, quiet);
		if (spirv.empty()) return VK_NULL_HANDLE;
		VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		info.codeSize = spirv.size() * 4;
		info.pCode = spirv.data();
		VkShaderModule m = VK_NULL_HANDLE;
		vkCreateShaderModule(VulkanContext::Get().GetDevice(), &info, nullptr, &m);
		return m;
	}

	void DestroyModule(VkShaderModule module) {
		if (module) vkDestroyShaderModule(VulkanContext::Get().GetDevice(), module, nullptr);
	}

}
