#pragma once

/**
 * @file GlslCompiler.h
 * @brief GLSL of the Vulkan scene renderer to SPIR-V (shaderc), through the cache on disk (SpirvCache). No graphics
 * API: from any thread, and whichever one the engine runs on (Renderer/Style checks the user's shaders with it).
 */

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::GlslCompiler {

	enum class Stage { Vertex, Fragment, Compute };

	// False when it does not compile: `log` says why, with `name` as the file of its lines
	bool ToSpirv(const std::string& source, Stage stage, const char* name, const std::vector<const char*>& defines,
		std::vector<uint32_t>& spirv, std::string& log);

}
