#pragma once

/**
 * @file ModelSummary.h
 * @brief What a model file contains, read without loading it: geometry counts, materials, the
 * images they use (and whether they are on disk), animations, skeleton, lights and size. The
 * import dialog shows it before anything is imported.
 */

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace Lunex {

	struct ModelSummary {
		struct Material {
			std::string Name;
			uint32_t Textures = 0;
		};
		struct Image {
			std::string Reference;   // as the file writes it
			bool Embedded = false;   // stored inside the model file
			bool Found = false;      // embedded, or a file on disk
		};

		bool Valid = false;
		std::string Error;

		uint32_t Meshes = 0;
		uint32_t Vertices = 0;
		uint32_t Triangles = 0;
		glm::vec3 BoundsMin{ 0.0f };
		glm::vec3 BoundsMax{ 0.0f };   // in the file's units, node transforms applied

		std::vector<Material> Materials;
		std::vector<Image> Images;
		std::vector<std::string> Animations;
		uint32_t Bones = 0;
		uint32_t Lights = 0;
		uint32_t Cameras = 0;

		uint32_t MissingImages() const;
		glm::vec3 Size() const { return BoundsMax - BoundsMin; }

		static ModelSummary Read(const std::filesystem::path& path);
	};

}
