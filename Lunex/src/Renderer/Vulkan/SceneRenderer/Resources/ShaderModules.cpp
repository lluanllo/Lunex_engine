#include "stpch.h"
#include "ShaderModules.h"

#include "Renderer/Shaders/ShaderSource.h"
#include "Renderer/Shaders/GlslCompiler.h"
#include "Log/Log.h"

namespace Lunex::VulkanScene {

	std::string RasterShaderSource(const char* file) { return ShaderSource::Load(std::string("vulkan/raster/") + file); }

	VkShaderModule CompileModule(const std::string& source, ShaderStage stage, const char* name,
		const std::vector<const char*>& defines, bool quiet) {
		const auto kind = stage == ShaderStage::Vertex ? GlslCompiler::Stage::Vertex : stage == ShaderStage::Compute ? GlslCompiler::Stage::Compute : GlslCompiler::Stage::Fragment;
		std::vector<uint32_t> spirv;
		std::string log;
		if (!GlslCompiler::ToSpirv(source, kind, name, defines, spirv, log)) {
			if (!quiet) LNX_LOG_ERROR("Vulkan scene shader {0}: {1}", name, log);
			else LNX_LOG_WARN("Vulkan graph shader {0}: {1}", name, log);
			return VK_NULL_HANDLE;
		}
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
