#pragma once

/**
 * @file Hair.h
 * @brief What grows on the skin of a mesh: strands, cards cut from an atlas (Scan.h), 3D models or things of nature. Where and
 * how long come from vertex groups. Plain CPU work, any thread; the same style and skin always give the same hair.
 * Its vertices carry what those of a plant do (Builder.h), so the wind moves it.
 */

#include "Builder.h"
#include "HairChains.h"
#include "HairGuides.h"
#include "HairWeave.h"

#include <glm/glm.hpp>

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Nature {

	enum class HairShape : uint8_t { Strands, Cards, Models, Nature };

	struct HairStyle {
		HairShape Is = HairShape::Strands;
		std::string Source;                    // cards: folder of a scan; models: .lumesh; nature: .lunature
		int Seed = 1;
		// How many, and where
		int Count = 2000;
		std::string DensityGroup, LengthGroup;
		bool DensityInvert = false, LengthInvert = false;
		// Each one
		float Length = 0.25f, LengthVary = 0.25f;
		float Width = 0.003f;                  // strands: meters at the root. Cards: times their own
		float Taper = 0.8f;                    // how much thinner the tip is
		int Segments = 6;
		// Which way
		float Spread = 15.0f;                  // degrees away from the normal, by chance
		glm::vec3 Comb{ 0.0f };                // direction it is combed to, in the space of the mesh; its length is how much
		float Gravity = 0.3f;
		float Frizz = 0.1f;
		float Curl = 0.0f, CurlTurns = 3.0f;   // radius in lengths, and turns
		// Hairs around each one
		int Children = 0;
		float ChildRadius = 0.02f;             // meters
		float Clump = 0.4f;                    // how much they close at the tip
		// Gathered in locks all over it: dreadlocks, braids. Each one grows as its middle hair does
		int Locks = 0;
		Weave LockIs = Weave::Dreadlock;
		float LockWidth = 0.008f;              // meters, its radius
		float LockTip = 0.7f, LockTurns = 3.0f, LockFuzz = 0.12f;
		// Look (strands; cards take the picture, tinted)
		glm::vec3 Root{ 0.09f, 0.045f, 0.02f }, Tip{ 0.32f, 0.18f, 0.09f };
		float Tint = 0.0f;
		float Roughness = 0.45f, Translucent = 0.25f;
		float Soft = 0.6f;                     // shaded as the skin under it
		float Sway = 0.25f;                    // how far a wind of 12 m/s takes a tip, in lengths
		// Combed by hand: in place of Comb and Gravity. Never changed, another one takes its place
		std::shared_ptr<const HairGroom> Groom;
		bool operator==(const HairStyle&) const = default;
	};

	// The mesh it grows on, all its parts together
	struct HairSkin {
		std::vector<glm::vec3> Positions, Normals;
		std::vector<uint32_t> Indices;
		float Meter = 1.0f;                    // what a meter of the style is in this mesh
		std::vector<float> Density, Length, Hold;   // by vertex, 0..1; empty: 1
		// Of a skinned one: its hair goes with its bones
		std::vector<std::array<glm::ivec4, 2>> Bones;
		std::vector<std::array<glm::vec4, 2>> Weights;
		int Palette = 1;                       // how many bones it has: those of the hair come after them
	};

	struct HairGrowth {
		Recipe Of;                             // the parts its surfaces are of
		Shape Made;
		// By surface and vertex, when the skin has bones
		std::vector<std::vector<std::array<glm::ivec4, 2>>> Bones;
		std::vector<std::vector<std::array<glm::vec4, 2>>> Weights;
		std::shared_ptr<HairRig> Rig;          // null: it does not move on its own
	};

	// The recipe its materials are made from: that of `plant` for HairShape::Nature. Its scans and models must be open (OpenAll)
	Recipe HairRecipe(const HairStyle& style, const Recipe* plant);
	// `physics`: with chains that move it (HairChains.h), if it is on
	HairGrowth GrowHair(const HairStyle& style, const HairSkin& skin, const Recipe& recipe, const std::function<bool()>& stop = {}, const HairPhysics& physics = {});

	// Guides over the skin that say what the style does now, ready to be combed
	HairGroom MakeGroom(const HairStyle& style, const HairSkin& skin, int guides = 300);
	// How long the hair of each guide would be if its Length were 1, in the space of the mesh
	std::vector<float> LengthsOf(const HairGroom& groom, const HairStyle& style, const HairSkin& skin);

}
