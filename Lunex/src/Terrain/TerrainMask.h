#pragma once

/**
 * @file TerrainMask.h
 * @brief What the brushes leave alone, like the mask of ZBrush: one value per height, 0 free and 1 protected. It is
 * painted with the Mask brush or made from the shape of the ground (slope, height, hollows), and softened, grown or
 * turned around afterwards. No values at all is no mask.
 */

#include "Terrain/Heightfield.h"

#include <cstdint>
#include <vector>

namespace Lunex::Terrain {

	class TerrainMask {
	public:
		bool IsEmpty() const { return m_Values.empty(); }
		// (null when there is none: what the brushes take)
		const std::vector<float>* Get() const { return m_Values.empty() ? nullptr : &m_Values; }
		const std::vector<float>& Values() const { return m_Values; }
		// Another number with every change, never one that another mask has: an undo puts back a mask made anew
		uint64_t Revision() const { return m_Revision; }

		void Clear();
		// `values` as many as the heights have; anything else clears it
		void Assign(const Heightfield& heights, std::vector<float> values);
		// The values to write in, all 0 at first. Call Touch when done
		std::vector<float>& Edit(const Heightfield& heights);
		void Touch();

		void Invert(const Heightfield& heights);
		void Blur(const Heightfield& heights, int samples);
		void Sharpen(const Heightfield& heights);
		// Wider (positive) or narrower by some samples
		void Grow(const Heightfield& heights, int samples);

		// Protects slopes between two angles (degrees), heights between two values, and what is lower (or higher) than
		// the ground `samples` around it. `soft` in the same units as the limits
		void FromSlope(const Heightfield& heights, float from, float to, float soft);
		void FromHeight(const Heightfield& heights, float from, float to, float soft);
		void FromHollows(const Heightfield& heights, int samples, bool ridges);

		// To another number of samples per side
		void Resample(const Heightfield& before, const Heightfield& after);

	private:
		std::vector<float> m_Values;
		uint64_t m_Revision = 0;
	};

	// A value per sample moved to another grid of the same terrain (bilinear)
	std::vector<float> ResampleGrid(const std::vector<float>& values, int from, int to);

}
