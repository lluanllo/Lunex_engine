#pragma once

/**
 * @file ImageSampler.h
 * @brief Images read on the CPU by graphs evaluated there (geometry nodes: heightmaps, masks):
 * loaded once per file version, linear light, sampled with the texture conventions of the
 * engine (UV v up, Blender's interpolation and extension modes).
 */

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Lunex::Graph::ImageSampler {

	struct Image {
		int Width = 0, Height = 0;
		std::vector<glm::vec4> Pixels;   // row 0 at the top, linear
	};

	enum class Interpolation { Linear, Closest };
	enum class Extension { Repeat, Extend, Clip, Mirror };

	// Null when the file can't be read. `path` absolute or relative to the project assets
	std::shared_ptr<const Image> Load(const std::string& path);
	// The files read until now
	std::vector<std::string> LoadedFiles();
	glm::vec4 Sample(const Image& image, const glm::vec2& uv, Interpolation interpolation, Extension extension);

}
