#include "stpch.h"
#include "GlslCompiler.h"

#include "Renderer/Shaders/SpirvCache.h"

#include <shaderc/shaderc.hpp>

namespace Lunex::GlslCompiler {

	bool ToSpirv(const std::string& source, Stage stage, const char* name, const std::vector<const char*>& defines,
		std::vector<uint32_t>& spirv, std::string& log) {
		const shaderc_shader_kind kind = stage == Stage::Vertex ? shaderc_vertex_shader : stage == Stage::Compute ? shaderc_compute_shader : shaderc_fragment_shader;
		std::vector<std::string> flags = { "raster", "vulkan1.3", "performance" };
		for (const char* d : defines) flags.emplace_back(d);
		const std::string key = SpirvCache::Key(source, static_cast<int>(kind), flags);
		if (SpirvCache::Load(key, spirv)) return true;

		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
		options.SetOptimizationLevel(shaderc_optimization_level_performance);
		for (const char* d : defines) options.AddMacroDefinition(d);
		const auto result = compiler.CompileGlslToSpv(source, kind, name, options);
		if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
			log = result.GetErrorMessage();
			spirv.clear();
			return false;
		}
		spirv.assign(result.cbegin(), result.cend());
		SpirvCache::Store(key, spirv);
		return true;
	}

}
