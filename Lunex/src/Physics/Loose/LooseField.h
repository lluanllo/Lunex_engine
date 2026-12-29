#pragma once

/**
 * @file LooseField.h
 * @brief Snow, sand, ash and mud that lie on the ground: how thick they are over each cell of a level grid. What presses
 * them sinks until they are packed enough to hold it, what does not pack goes to the sides, and what is too steep slides.
 * Only glm: the tests build it alone.
 *
 * A place in it is (x, z) in metres from its first corner; heights are metres over its origin. A cell has the thickness
 * of its material and its mass, as the metres that it would be thick if it were loose: thickness / mass is how packed it
 * is. It works by tiles, and those where nothing happens cost nothing.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

namespace Lunex {

	class LooseField {
	public:
		static constexpr int kTile = 32;             // cells
		static constexpr int kMaxCells = 1 << 20;
		static constexpr float kNothing = std::numeric_limits<float>::max();

		struct Material {
			float Repose = 34.0f;                    // degrees: steeper than this, it slides
			float PackedRepose = 40.0f;              // and once it is packed
			float Packs = 0.1f;                      // share of its thickness that it can lose: snow 0.7, sand 0.1
			float Strength = 6000.0f;                // Pa that it holds when it is loose
			float ToSides = 0.6f;                    // of what is pressed, how much goes to the sides instead of packing
			float Density = 1500.0f;                 // kg per cubic metre, loose
			float Flow = 0.5f;                       // how fast it slides, 0..1
			float Breaks = 0.0f;                     // of what goes to the sides, how much comes off it as lumps (LooseGrains)
			float WindFrom = 6.0f;                   // m/s of the air that begins to carry it, loose
			float Drifts = 0.0f;                     // how fast the wind carries it; 0: never
		};

		// What a thing covers, seen from above
		struct Print {
			glm::ivec2 From{ 0 }, Size{ 0 };
			std::vector<float> Under, Over;          // its lowest and highest point over each cell; kNothing: it does not cover it
			bool Empty() const { return Size.x <= 0 || Size.y <= 0; }
		};
		// Gap: from the material up to the thing
		struct Contact { glm::vec2 At{ 0.0f }; float Height = 0.0f, Gap = 0.0f, Area = 0.0f, Holds = 0.0f; glm::vec3 Normal{ 0.0f, 1.0f, 0.0f }; };
		struct Pressed {
			float Volume = 0.0f, Work = 0.0f;        // cubic metres that it took the place of; joules
			float Broken = 0.0f;                     // cubic metres that are no longer in the field: whoever asked has to put them somewhere
		};

		// `bed`: height of the ground under each cell (x first); `thick`: of the loose material on it, nothing where < 0
		void Make(int across, int along, float cell, std::vector<float> bed, std::vector<float> thick, const Material& material);
		// The highest place of the ground over each cell between `lowest` and `highest`; `lowest` where there is none.
		// `corners`: three for each triangle, in its space
		static std::vector<float> BedOf(const std::vector<glm::vec3>& corners, int across, int along, float cell, float lowest, float highest);
		// The ground changed: what is on it goes down or up with it
		void SetBed(const std::vector<float>& bed);
		// Of what falls, the share of each cell (0..1): the shape of where it snows. Without it, all of it everywhere
		void SetFallShare(std::vector<float> share) { m_FallShare = std::move(share); }
		void SetMaterial(const Material& material) { m_Of = material; }
		const Material& GetMaterial() const { return m_Of; }

		bool Empty() const { return m_Bed.empty(); }
		int Across() const { return m_Across; }
		int Along() const { return m_Along; }
		float Cell() const { return m_Cell; }
		glm::vec2 Size() const { return m_Cell * glm::vec2(m_Across, m_Along); }

		// ---- What touches it ----
		// Three corners for each triangle, in its space. False: it is not over it
		bool Cover(const std::vector<glm::vec3>& corners, Print& out) const;
		// The material gets out of the way of `print`, that moves with `velocity` (x, z)
		Pressed Press(const Print& print, const glm::vec2& velocity);
		// Where it holds what has pressed it; `most` places at most (of larger areas then)
		void Contacts(const Print& print, size_t most, std::vector<Contact>& out) const;
		// A sole: an ellipse turned to `forward`, down to `height` at most, as far as `pressure` (Pa) gets
		Pressed Step(const glm::vec2& at, const glm::vec2& forward, const glm::vec2& half, float height, float pressure);
		// Throws it out of a hole. Cubic metres that came out; `broken`: those of them that are for the caller to throw
		float Dig(const glm::vec2& at, float radius, float depth, float* broken = nullptr);
		// A lump lands: cubic metres, in the cells round a place
		void Drop(const glm::vec2& at, float volume);
		// Adds cubic metres in a round place; negative takes them away
		void Pour(const glm::vec2& at, float radius, float volume);

		// While a step runs: nothing flows in under these
		void Block(const Print& print);
		void ClearBlocked();

		// ---- Time ----
		// `falls`: loose metres that fall per second (negative: it melts)
		void Step(float dt, float falls = 0.0f);
		// What the wind took from a tile: metres from the first corner, cubic metres
		struct Blown { glm::vec2 At{ 0.0f }, Wind{ 0.0f }; float Volume = 0.0f; };
		// The wind (x, z, in m/s) carries what is loose in hops, more where it faces it, and leaves it behind what stands in
		// its way: drifts and ripples. Some tiles in each step. `round`: what leaves by one side comes in by the other
		void Blow(float dt, const std::function<glm::vec2(const glm::vec2&)>& windAt, bool round, std::vector<Blown>* blown = nullptr);
		// Cells as low as this have no ground: nothing lands there
		void SetNoGround(float height) { m_NoGround = height; }
		// Until nothing slides, `steps` at most
		void Settle(int steps);
		void WakeAll();

		// ---- Reading it ----
		size_t Index(int x, int z) const { return static_cast<size_t>(z) * m_Across + x; }
		float Bed(int x, int z) const { return m_Bed[Index(x, z)]; }
		float Thick(int x, int z) const { return m_Thick[Index(x, z)]; }
		float Top(int x, int z) const { const size_t i = Index(x, z); return m_Bed[i] + m_Thick[i]; }
		float Packed(int x, int z) const { return PackedOf(Index(x, z)); }      // 0 loose .. 1 as packed as it can be
		// Of the surface at a place; false: out of it
		bool TopAt(const glm::vec2& at, float& height, float& thick) const;
		// How high something that presses this much ends
		float HoldsAt(int x, int z, float pressure) const;
		// How stirred up its surface is, 0 smooth .. 1 all lumps
		float Stirred(int x, int z) const { return m_Stirred[Index(x, z)]; }
		double Mass() const;                         // cubic metres, as if all of it were loose

		int TilesAcross() const { return m_Tiles.x; }
		int TilesAlong() const { return m_Tiles.y; }
		int AwakeTiles() const { return m_AwakeCount; }
		// The tiles that changed since they were last taken
		std::vector<int> TakeChanged();
		// Something that is drawn with a tile changed
		void Redraw(int tile) { m_Changed[static_cast<size_t>(tile)] = 1; }

	private:
		float PackedOf(size_t i) const;
		float HoldsNow(size_t i) const;              // Pa
		float ThickUnder(size_t i, float pressure) const;
		void Add(size_t i, float mass);
		void Touch(int x, int z, uint8_t steps = 12);   // its tile and those next to it wake up
		float InTheWay(size_t i) const;              // height that the wind meets there
		float Shade(int x, int z, const glm::vec2& way) const;   // 0 in the open .. 1 behind something
		float Lower(size_t i, float thick, float toSides);   // mass that has no place left
		void Spread(const Print& print, float mass, const glm::vec2& velocity);
		bool Relax(int tile, bool backwards);

		int m_Across = 0, m_Along = 0;
		float m_Cell = 0.1f;
		glm::ivec2 m_Tiles{ 0 };
		Material m_Of;
		std::vector<float> m_Bed, m_Thick, m_Mass, m_Roof, m_Tall, m_FallShare, m_Stirred;
		std::vector<uint32_t> m_Blocked;
		std::vector<uint8_t> m_Awake, m_Changed;     // of each tile: steps left until it sleeps
		int m_AwakeCount = 0;
		int m_NextFall = 0, m_NextBlown = 0;
		float m_NoGround = -kNothing;
		uint32_t m_Gust = 1;
		bool m_Backwards = false;
	};

}
