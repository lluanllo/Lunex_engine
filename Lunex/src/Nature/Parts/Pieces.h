#pragma once

/**
 * @file Pieces.h
 * @brief What the makers of each kind of part share: the place a piece grows at, and what it leaves for others to grow on
 */

#include "Nature/Builder.h"
#include "Nature/Chance.h"
#include "Crown.h"

#include <glm/gtc/constants.hpp>

namespace Lunex::Nature {

	inline constexpr float kPi = glm::pi<float>(), kTau = glm::two_pi<float>();

	inline glm::vec3 Unit(const glm::vec3& v, const glm::vec3& otherwise = { 0, 1, 0 }) {
		const float l = glm::length(v);
		return l > 1e-8f ? v / l : otherwise;
	}
	inline glm::vec3 Across(const glm::vec3& v) { return Unit(glm::cross(v, std::abs(v.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0))); }
	inline glm::vec3 Turned(const glm::vec3& v, const glm::vec3& axis, float angle) {
		const float c = std::cos(angle), s = std::sin(angle);
		return v * c + glm::cross(axis, v) * s + axis * glm::dot(axis, v) * (1.0f - c);
	}
	inline float Smooth(float from, float to, float x) {
		const float t = glm::clamp((x - from) / (to - from), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	// A point of the middle line of a piece
	struct Station {
		glm::vec3 Position{ 0.0f }, Along{ 0, 1, 0 }, Side{ 1, 0, 0 };   // Side: across, carried without twisting
		float Radius = 0.0f, Distance = 0.0f, T = 0.0f;                  // T: 0..1 of the whole stem, forks included
	};

	// Something others can grow on
	struct Piece {
		const Part* Of = nullptr;
		uint64_t Key = 0;
		std::vector<Station> Line;             // in order; at least two
		float T0 = 0.0f, T1 = 1.0f, Length = 0.0f;   // Length: of the whole stem
		size_t Surface = 0, FirstIndex = 0, IndexCount = 0;   // its triangles
		float Sway = 0.0f, Moment = 0.0f;      // of its base (see Builder.h)
		float Bend = 0.0f;                     // meters its tip goes beyond its base
		float SwayAt(float t) const { return Sway + Bend * t * t; }   // (T of the whole stem: its forks go with it)
		float Scale = 1.0f;
		bool Dead = false;                     // dry: nothing grows on it

		Station At(float t) const;
	};

	// Where one piece goes
	struct Site {
		glm::vec3 Position{ 0.0f }, Direction{ 0, 1, 0 };
		glm::vec3 Face{ 0, 0, 1 };             // where its upper side looks, across Direction
		glm::vec3 Normal{ 0, 1, 0 };           // of what it grows on
		float HostRadius = 0.0f, HostLength = 0.0f;
		float Scale = 1.0f;
		uint64_t Key = 0;
		float Sway = 0.0f, Moment = 0.0f;
		glm::vec3 HostAt{ 0.0f }, HostAlong{ 0, 1, 0 };   // of a stem on the side of another: its middle line there
		float Share = 1.0f;                               // of the section of what carries it (pipe model)
		float HostLeft = 1e9f;                            // meters that a host with a blunt end goes on beyond it
		bool Dead = false;
	};

	// A rock in its own space: a field of stones is made of a few of them, turned
	struct Stone { std::vector<Vertex> Vertices; std::vector<uint32_t> Indices; };

	struct Workshop {
		const Recipe& Of;
		Shape& Out;
		const std::function<bool()>& Stop;
		bool Full = false;
		Crown Envelope;               // of the part being made (none: as it grows)
		int Level = 0;                // how many stems it is from the ground one
		std::vector<std::pair<uint32_t, Stone>> Stones;   // by the part they are of

		bool Enough() {
			if (Stop && Stop()) Out.Stopped = true;
			return Out.Stopped || Full;
		}
		size_t SurfaceOf(const Part& part, Skin skin);
	};

	uint32_t AddVertex(Surface& s, const glm::vec3& p, const glm::vec3& n, const glm::vec2& uv, const glm::vec2& uv1, const glm::vec4& color);

	// Each one adds the triangles of a piece, and what it leaves to grow on to `pieces`
	void MakeStem(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);
	void MakeLeaf(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);
	void MakeBody(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);
	void MakePlate(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);
	void MakeRock(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);
	// The levels of a surface whose pieces are loose, once they are all made
	void MakeFar(const Part& part, Surface& surface, size_t index, const std::vector<Piece>& pieces);
	void MakeModel(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);
	void MakeCrystal(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces);

}
