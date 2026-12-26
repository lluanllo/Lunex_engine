#pragma once

/**
 * @file WaterField.h
 * @brief The surface of a body of water as heights over cells: waves that travel as fast as its depth lets them, and a
 * steady current that goes round what is in its way, faster where it is narrow. Bodies push it aside and drag it.
 * Only glm: the tests build it alone.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class WaterField {
	public:
		static constexpr float kDry = 0.02f;           // metres: with less it is ground

		// `depth`: of each cell (WaterShape::Depths)
		void Build(int across, int along, const glm::vec2& cell, std::vector<float> depth);
		// A current along it, `speed` m/s on average where it is level. `slope`: of each row (WaterShape::Slope), empty = level
		void SetCurrent(float speed, const std::vector<float>& slope);

		struct Settings {
			float Gravity = 9.81f;
			float Damping = 0.25f;                     // 1/s, of its waves
			float FoamLife = 3.0f;                     // seconds
			float Turbulence = 1.0f;                   // how much the current ruffles it
			bool OpenEnds = false;                     // waves leave by its first and last rows (a river)
			bool OpenSides = false;                    // and by its sides (a piece of the sea)
		};
		void Step(float dt, const Settings& settings);
		void Calm();                                   // still again
		// Goes on from how another one of the same size was
		void TakeWaves(const WaterField& from);
		bool Quiet() const { return m_Quiet; }         // nothing moves but the steady current

		// ---- What bodies do to it, before each Step ----
		// Room taken from the water by something at a place, cubic metres: said again at every step while it is there
		void Displace(const glm::vec2& at, float volume);
		// A push (N s for each kg/m3 of the water) across and along
		void Push(const glm::vec2& at, const glm::vec2& impulse);
		// The air over it and what pushes it, across and along: `air` m/s, `push` m/s2, for each cell (no effect: zeros)
		struct Breeze { glm::vec2 Air{ 0.0f }, Push{ 0.0f }; float Blow = 0.0f; };
		void Blow(const std::vector<Breeze>& breeze, float dt);
		// Raises or lowers it at once, metres, round a place
		void Splash(const glm::vec2& at, float radius, float height, float foam);

		// ---- Asking it ----
		float Height(const glm::vec2& at) const;       // over the still surface
		float Depth(const glm::vec2& at) const;        // of the still water. 0: ground
		glm::vec2 Velocity(const glm::vec2& at) const; // across and along, waves included
		float Foam(const glm::vec2& at) const;

		int Across() const { return m_W; }
		int Along() const { return m_L; }
		const std::vector<float>& Heights() const { return m_Eta; }
		const std::vector<float>& Depths() const { return m_Depth; }
		const std::vector<float>& Foams() const { return m_Foam; }
		const std::vector<glm::vec2>& Current() const { return m_Current; }   // of each cell
		double Volume() const;                         // m3 over the still surface

	private:
		size_t At(int x, int y) const { return static_cast<size_t>(y) * m_W + x; }
		bool Wet(size_t i) const { return m_Depth[i] > kDry; }
		float Blend(const std::vector<float>& field, const glm::vec2& at) const;
		void Advect(float dt);
		void SolveCurrent(float speed);

		int m_W = 0, m_L = 0;
		glm::vec2 m_Cell{ 1.0f };
		std::vector<float> m_Depth, m_Eta, m_Foam;
		std::vector<float> m_U, m_V;                   // on the right and on the far side of each cell
		std::vector<float> m_OpenU, m_OpenV;           // depth between both cells, 0 where one is dry
		std::vector<glm::vec2> m_Current;
		std::vector<float> m_Rest;                     // height the current holds it at: it piles up before what stops it
		std::vector<float> m_Churn;                    // how broken it is there, 0..1
		std::vector<float> m_Room, m_RoomTaken, m_Work;
		bool m_Flows = false, m_Quiet = true, m_Touched = false;
		uint32_t m_Random = 1;
	};

}
