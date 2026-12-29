#pragma once

/**
 * @file ScanMaker.h
 * @brief Makes scan folders (Nature/Scan.h) out of the pictures of a user: a sheet of leaves, twigs or branches, or a
 * tileable set of bark or stone. The files are the ones of scripts/nature/make_scans.py. No GPU, no globals: any thread.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::Nature {

	struct SheetSource {
		std::filesystem::path Color, Opacity, Normal, Roughness, Height, Occlusion;   // only Color is needed
		bool NormalFlipped = false;            // DirectX green
	};

	struct SheetCut {
		glm::vec4 Box{ 0, 0, 1, 1 };           // x0, y0, x1, y1 of the image coordinates, which count from the bottom like those of cuts.txt
		int Up = 0;                            // where its tip is: 0 up, 1 right, 2 down, 3 left
		bool On = true;
	};

	struct Sheet {
		int Width = 0, Height = 0;
		std::vector<uint8_t> Rgba;             // the color with its opacity, top row first, at most 2048
		std::vector<SheetCut> Cuts;
	};

	// Reads the color and the opacity and finds the cuts
	bool OpenSheet(const SheetSource& source, Sheet& sheet, std::string& error);
	// Regions of more than `alpha`, closing gaps of `gap` pixels of a mask of 512, of at least `least` of the image
	void FindCuts(Sheet& sheet, float alpha, int gap, float least);
	// Where the tip of what is in a box seems to be
	int GuessUp(const Sheet& sheet, const glm::vec4& box, float alpha);

	bool MakeLeafScan(const SheetSource& source, const Sheet& sheet, const std::filesystem::path& folder, std::string& error);
	// `meters`: what the picture covers. `depth`: of its relief, in meters
	bool MakeSkinScan(const SheetSource& source, glm::vec2 meters, float depth, const std::filesystem::path& folder, std::string& error);

}
