#pragma once

/**
 * @file Recipe.h
 * @brief What a thing of nature is made of: a tree of parts. Each part is a rule (a stem, a leaf, a rock, a crystal...)
 * that puts its pieces on the ground or on the pieces of another part: leaves on twigs, twigs on a trunk, mushrooms on
 * its bark, crystals on a rock. Builder.h turns it into a mesh, a different one for every seed.
 *
 * The numbers of every part live in one array, described by one table (Params): the file, the panel, the
 * variations and the scripts work with any of them without knowing which ones there are.
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace YAML { class Emitter; class Node; }

namespace Lunex::Nature {

	enum class Kind : uint8_t { Stem, Leaf, Body, Plate, Rock, Crystal, Model, Lichen, Count };

	// Every number a part may have. Which ones mean something for a kind, their limits and their names: Params()
	enum class P : uint8_t {
		// Where its pieces go
		Place, Amount, Group, Arrange, Turn, From, To, Area, FacingUp, Angle, AngleEnd, AngleVary, SizeVary, Sink, Shade,
		// Size
		Length, Radius, Width, Depth, Thick,
		// Stems
		TipRadius, Flare, FlareHeight, Ridges, RidgeDepth, RidgeRise, Lumps, LumpSize, Flat,
		Bend, Wander, WanderSize, Light, Weight, Creep, Curl, Coil, CoilWidth, Forks, ForkAngle, End, Hollow,
		Tunnel, Open, OpenAt, OpenLength, Splinters, Twist, Knots, KnotSize, KnotHoles, Splits, SplitDepth, Bare,
		// Leaves and petals
		Outline, Lobes, LobeDepth, Stalk, Fold, Cup, Ruffle, Ruffles, FaceLight, Round, Cross,
		// Bodies
		Form, Ribs, RibDepth,
		// Plates
		Lift, Ragged,
		// Rocks
		RockForm, Fused, Cuts, Edge, Flakes, FlakeSize, Chips, Rough, RoughSize, Strata, StrataDepth, Tilt, Cracks, CrackDepth, Holes, HoleSize, Erosion, Veins, VeinWidth, VeinDepth,
		// Crystals
		Habit, Sides, TipLength, Uneven, Steps,
		// How it looks
		Tint, Pattern, PatternSize, Relief, Roughness, Silk, Translucent, Glow, GlowAt, Pulse, Growth,
		// Growth of trees
		Collar, Pipe, LightSeek, Dead,
		// The other face of a leaf
		Underside, UnderRough,
		// Fractures and wear of rocks
		Joints, JointSpacing, JointTurn, JointLean, Wear,
		// Lichens
		LichenForm, Colonies, Across, UpperSide, Compass, CompassWay, Lowest, Cups, Reach, Shuffle,
		// What is born under this height does not grow: cattle eat it
		Browse,
		// The shape the crown is kept in (Parts/Crown.h)
		Crown, CrownWidth, CrownHeight, CrownBase, CrownFill, CrownRough,
		Detail,
		Count
	};
	inline constexpr size_t kParams = static_cast<size_t>(P::Count);

	enum class CrownShape { None, Dome, Sphere, Cone, Column, Vase, Umbrella };
	enum class Place { Ground, Along, Tip, Surface };
	enum class Arrange { Spiral, TwoRows, Random };
	enum class StemEnd { Point, Round, Sawn, Broken };
	enum class Outline { Strip, Oval, Lance, Drop, Heart, Disc, Fan, Needle, Lobed, Hand, Petal, Spoon, Elliptic };
	enum class BodyForm { Ball, Drawn, Cap, Cup, Shelf };
	enum class RockForm { Boulder, Pebble, Shard, Slab, Cliff, Column, Spire };
	enum class Habit { Quartz, Double, Blade, Cube, Octahedron, Shard };
	enum class Pattern { Bark, SmoothBark, Wood, Leaf, Petal, Flesh, Stone, Layers, Crystal, Ore, Needles, Bands, Lichen };
	enum class GlowAt { All, Tips, Veins, Spots, Edges };

	struct ParamInfo {
		P Id;
		const char* Key;      // in the file, and for scripts
		const char* Label;
		const char* Group;
		const char* Help;
		float Min, Max, Default;
		uint32_t Kinds;       // one bit per Kind
		const char* Format = "%.2f";
		std::span<const char* const> Options = {};   // the value is one of these
		bool Whole = false;   // a whole number

		bool For(Kind kind) const { return Kinds & (1u << static_cast<int>(kind)); }
	};
	std::span<const ParamInfo> Params();
	const ParamInfo& Info(P id);
	const ParamInfo* FindParam(const std::string& key);
	const char* KindName(Kind kind);
	const char* KindHelp(Kind kind);

	// Five heights at equal distances, joined by a soft line that never goes under 0
	struct Curve {
		std::array<float, 5> Y{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
		float At(float t) const;
		bool operator==(const Curve&) const = default;
	};

	struct Part {
		uint32_t Id = 0;                 // of its own in the recipe: never reused, its chance comes from it
		uint32_t On = 0;                 // Id of the part it grows on (0: the ground)
		std::string Name;
		Kind Is = Kind::Stem;
		bool Hidden = false;
		std::array<float, kParams> Values{};
		Curve Sizes;                     // how large each piece is by its place on what it grows on
		Curve Profile;                   // how thick a piece is along itself
		std::array<glm::vec3, 4> Colors{};   // main, second, inside (cuts, undersides), glow
		std::string Scan;                // folder of a photograph it is made of (Scan.h); "" = drawn by its Pattern
		std::string Mesh;                // of a model: the .lumesh (Solid.h)
		std::string Material;            // a .lumat instead of the look made here ("" = the look)

		float Get(P id) const { return Values[static_cast<size_t>(id)]; }
		int Int(P id) const { return static_cast<int>(Get(id) + 0.5f); }
		template<typename E> E As(P id) const { return static_cast<E>(Int(id)); }
		Part& Set(P id, float value) { Values[static_cast<size_t>(id)] = value; return *this; }
		template<typename E> requires std::is_enum_v<E> Part& Set(P id, E value) { return Set(id, static_cast<float>(value)); }
		bool operator==(const Part&) const = default;
	};
	inline bool IsOpen(const Part& p) { return p.Is == Kind::Stem && p.Get(P::Hollow) > 0.05f && (p.Get(P::Tunnel) > 0.01f || p.Get(P::Open) > 0.01f); }   // a hollow with walls
	Part MakePart(Kind kind);            // with the usual values of its kind (no Id)

	struct Recipe {
		uint32_t Seed = 1;
		float Size = 1.0f;               // of everything
		float Detail = 1.0f;             // triangles
		std::vector<Part> Parts;         // each one after the one it grows on

		const Part* Find(uint32_t id) const;
		Part* Find(uint32_t id);
		Part& Add(Kind kind, const std::string& name, uint32_t on = 0);
		void Remove(uint32_t id);        // with all that grows on it
		uint32_t Duplicate(uint32_t id); // with all that grows on it; the new one
		bool Move(uint32_t id, uint32_t on);   // false: it cannot grow on itself
		bool operator==(const Recipe&) const = default;
	};

	void Write(YAML::Emitter& out, const Recipe& recipe);
	Recipe Read(const YAML::Node& node);  // out of limits: brought into them; unknown things are skipped

	// Another one of its kind: the numbers that give the shape change up to `much` (0..1) of what makes sense for them
	Recipe Vary(const Recipe& recipe, float much, uint32_t seed);

}
