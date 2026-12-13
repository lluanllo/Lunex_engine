#pragma once

/**
 * @file ShaderModules.h
 * @brief GLSL of the scene renderer (assets/shaders/vulkan/raster, see the README of
 * assets/shaders) compiled to SPIR-V with shaderc at startup or on first use.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <string>
#include <vector>

namespace Lunex::VulkanScene {

	enum class ShaderStage { Vertex, Fragment, Compute };

	// Source of a file under assets/shaders/vulkan/raster
	std::string RasterShaderSource(const char* file);

	// Null when the source does not compile (logged as an error, or as a warning when `quiet`:
	// node graph materials the user is still editing)
	VkShaderModule CompileModule(const std::string& source, ShaderStage stage, const char* name,
		const std::vector<const char*>& defines = {}, bool quiet = false);

	void DestroyModule(VkShaderModule module);

}
