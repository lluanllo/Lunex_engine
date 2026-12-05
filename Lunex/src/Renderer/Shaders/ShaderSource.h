#pragma once

/**
 * @file ShaderSource.h
 * @brief GLSL files of the engine (assets/shaders), read from disk with their #include lines expanded.
 *
 * Every renderer that compiles GLSL at run time (OpenGL, the Vulkan raster and the path tracer) takes its
 * code from here, so no shader lives inside a C++ file. Layout of the folder: assets/shaders/README.md.
 *
 *  #include "file"   path relative to the file that includes it; every file goes in once per Load (as
 *                    with #pragma once), so a stage may include what its libraries already include
 */

#include <filesystem>
#include <string>

namespace Lunex {

	class ShaderSource {
	public:
		// Root of the shaders: assets/shaders, from the working directory of the editor or the game
		static const std::filesystem::path& Root();

		// Source of a file under Root() with its includes expanded (cached). Empty if the file is missing (logged);
		// a missing include becomes an #error line so the compiler names it
		static std::string Load(const std::string& path);

		// Forgets the cache: the next Load reads the files again
		static void ClearCache();
	};

}
