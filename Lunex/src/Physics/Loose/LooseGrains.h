#pragma once

/**
 * @file LooseGrains.h
 * @brief The lumps and grains that break off a LooseField: they take with them a part of what was pushed aside, fly,
 * bounce and roll, are pushed by what moves, and where they come to rest their material is ground again. Some of them stay
 * to be seen on it. Only glm: the tests build it alone.
 *
 * In the space of the field: metres, y up.
 */

#include "LooseField.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class LooseGrains {
	public:
		static constexpr int kMostFlying = 1024;
		static constexpr int kMostResting = 6000;
		static constexpr int kMostInTile = 420;

		struct Kind {
			float Size = 0.035f;                     // metres across, of a common one: they go from a third of it to twice as much
			float Stays = 0.8f;                      // share of them that is still seen once it lies on the ground
			float Bounce = 0.1f;
			float Drag = 0.4f;                       // per second
		};
		struct Grain {
			glm::vec3 At{ 0.0f }, Velocity{ 0.0f };
			float Radius = 0.0f;
			float Volume = 0.0f;                     // cubic metres of the field that it carries
			float Turn = 0.0f, Spin = 0.0f;          // radians, and in a second
			float Age = 0.0f;
			float Buried = 0.0f;                     // resting: how much had fallen when it came to rest
			uint32_t Seed = 0;
			bool Alive = false;
		};

		void Clear();
		void SetKind(const Kind& kind) { m_Kind = kind; }
		const Kind& GetKind() const { return m_Kind; }

		// They come out round the edge of an ellipse, more of them where it goes to. Cubic metres that found no place: they
		// go back to the field
		float Throw(const LooseField& field, const glm::vec2& middle, const glm::vec2& half, const glm::vec2& velocity, float up, float volume);
		// Something in the way of them, that moves: it carries along those that fly, breaks those that lie under it
		void Meet(const LooseField& field, const LooseField::Print& print, const glm::vec3& velocity);
		// A sole on them
		void Crush(LooseField& field, const glm::vec2& at, float radius);
		// `gravity`: metres per second squared, downwards
		void Step(LooseField& field, float dt, float gravity);
		// Metres that fell on all of it: those that lie there end under it
		void Bury(LooseField& field, float metres);

		int FlyingCount() const { return m_FlyingCount; }
		int RestingCount() const { return m_RestingCount; }
		// (each one keeps its place in the list while it flies)
		const std::vector<Grain>& Flying() const { return m_Flying; }
		const std::vector<Grain>& RestingIn(int tile) const;
		// How much of one that rests is over the surface, metres; negative: it is under it
		float Over(const Grain& grain) const { return grain.Radius * 0.35f - (m_Fallen - grain.Buried); }

	private:
		float Random();                              // 0..1
		void Rest(LooseField& field, Grain& grain);

		Kind m_Kind;
		std::vector<Grain> m_Flying;
		std::vector<int> m_Free;
		std::vector<std::vector<Grain>> m_Resting;   // of each tile, the oldest first
		int m_FlyingCount = 0, m_RestingCount = 0;
		float m_Owed = 0.0f;                         // cubic metres, less than one of them
		float m_Fallen = 0.0f, m_BuriedAt = 0.0f;
		uint32_t m_Seed = 1;
	};

}
