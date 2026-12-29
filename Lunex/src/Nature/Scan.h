#pragma once

/**
 * @file Scan.h
 * @brief Photographs of real leaves, petals, bark and stone that the parts of a recipe are made of (Lunex-Editor/assets/nature;
 * scripts/nature/make_scans.py makes them and says what each file has).
 *
 * Cuts: leaves, petals and twigs, each one with its outline as triangles: a leaf is geometry, not a transparent card.
 * Skins: pictures that repeat, with their relief, for stems and rocks.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Nature {

	struct Cut {
		struct Level { std::vector<glm::vec4> Points; std::vector<uint32_t> Indices; };   // x across, y 0..1 from base to tip; image coordinates
		std::vector<Level> Levels;             // finest first; at least one
		glm::vec4 Map{ 0, 1, 0, 1 };           // image coordinates of a place: (x + y * across, z + w * along)
		float Left = -0.5f, Right = 0.5f;      // across
	};

	struct Scan {
		std::string Folder;                    // as the recipe has it
		bool Skin = false;
		bool Mask = false;                     // cuts: its picture has holes (needles)
		float Cover = 1.0f;                    // how much of its outlines is not a hole
		glm::vec2 Meters{ 1.0f };              // skins: what the picture covers
		float Depth = 0.0f;                    // skins: of its relief, in meters
		glm::vec3 Mean{ 0.5f };                // its color, linear
		std::vector<Cut> Cuts;
		float Wide = 0.5f;                     // cuts: the usual width, in lengths
		int Width = 0, Height = 0;
		std::vector<uint8_t> Relief;

		float ReliefAt(glm::vec2 uv) const;    // -0.5..0.5
	};

	// Reads the scan of a folder and keeps it as `folder`. Null: there is none. Any thread
	std::shared_ptr<const Scan> OpenScan(const std::string& folder, const std::filesystem::path& at);
	// One that was opened before, or that is where its name says from the working folder. Null: none, or `folder` is empty
	std::shared_ptr<const Scan> FindScan(const std::string& folder);
	// The folders of the ones the engine comes with, by name
	std::vector<std::string> EngineScans(bool skins);

}
