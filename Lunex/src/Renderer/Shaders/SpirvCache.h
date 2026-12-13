#pragma once

/**
 * @file SpirvCache.h
 * @brief SPIR-V of the Vulkan shaders kept on disk (assets/cache/spirv), so a start does not compile them again.
 *
 * The path tracer alone has dozens of big stages; compiling them with shaderc takes close to a minute, and
 * until they are ready the game draws with the rasterizer and without the traced light. A compile is keyed
 * by everything that changes its output (expanded source, stage, defines, options and a version of the
 * cache), so an edited shader or include simply misses and is compiled and stored again.
 *
 * The exported game carries the editor's cache in its pack, and keeps adding to it in its own folder.
 */

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::SpirvCache {

	// Folder of the cache, from the working directory of the editor or the game
	const std::filesystem::path& Folder();

	// Key of one compile: kind is the shaderc stage, flags are the defines and options in a fixed order
	std::string Key(const std::string& source, int kind, const std::vector<std::string>& flags);

	// SPIR-V stored for the key; false when missing or damaged
	bool Load(const std::string& key, std::vector<uint32_t>& spirv);

	// Keeps a compile (safe from several threads); a failure only costs the next start a compile
	void Store(const std::string& key, const std::vector<uint32_t>& spirv);

}
