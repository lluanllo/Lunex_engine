#pragma once

/**
 * @file TraceShaders.h
 * @brief GLSL of the path tracer (assets/shaders/vulkan/pathtracer, see assets/shaders/README.md)
 * compiled to SPIR-V at run time, shader modules and compute pipelines.
 */

#include "RHI/Vulkan/VulkanContext.h"

#include <shaderc/shaderc.hpp>

#include <string>
#include <vector>

namespace Lunex::PathTrace {

	// Source of a file under vulkan/pathtracer/
	std::string TracerSource(const char* file);
	// Defines are NAME or NAME=VALUE; PT_CLOCK is added when the device has the shader clock. Empty on errors (logged)
	std::vector<uint32_t> CompileStage(const std::string& source, shaderc_shader_kind kind, const std::string& name, const std::vector<const char*>& defines);
	// Null for empty code
	VkShaderModule MakeModule(const std::vector<uint32_t>& spirv);
	// Compute pipeline of a file under vulkan/pathtracer/ (null on errors)
	VkPipeline CreateComputePipeline(const std::string& source, const char* name, VkPipelineLayout layout, const std::vector<const char*>& defines = {});

}
