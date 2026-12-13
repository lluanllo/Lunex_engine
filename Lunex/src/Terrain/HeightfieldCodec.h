#pragma once

/**
 * @file HeightfieldCodec.h
 * @brief Heights as text for the scene file (and the undo history, which compares scenes as
 * text). Heights are kept to 1/1024 of a unit; each one is stored as the difference to the one
 * before (zigzag varint), so flat and smooth ground takes one or two bytes per sample, then base64.
 */

#include <string>
#include <vector>

namespace Lunex::Terrain::HeightfieldCodec {

	std::string Encode(const std::vector<float>& heights);
	// False when the text does not hold `count` heights
	bool Decode(const std::string& text, size_t count, std::vector<float>& heights);

}
