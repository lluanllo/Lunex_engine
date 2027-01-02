#include "stpch.h"
#include "HairChains.h"
#include "Chance.h"
#include "Parts/Pieces.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Nature {

	namespace {
		constexpr float kStep = 1.0f / 120.0f;
		constexpr int kMostSteps = 6;
		constexpr float kMostSpeed = 25.0f;      // m/s

		// The spring (1/s2) that takes `share` of the way back in 1/60 s, in steps of kStep
		float Spring(float share) {
			const float stays = std::sqrt(1.0f - share);
			return (1.0f - stays) / (stays * kStep * kStep);
		}

		float SizeOf(const glm::mat4& m) { return std::max(glm::length(glm::vec3(m[1])), 1e-9f); }
		glm::quat TurnOf(const glm::mat4& m) {
			const glm::vec3 x = Unit(glm::vec3(m[0]), { 1, 0, 0 }), y = Unit(glm::vec3(m[1]) - x * glm::dot(glm::vec3(m[1]), x), Across(x));
			return glm::normalize(glm::quat_cast(glm::mat3(x, y, glm::cross(x, y))));
		}
		// The shortest turn from one direction to another
		glm::quat Between(const glm::vec3& a, const glm::vec3& b) {
			const float d = glm::dot(a, b);
			if (d < -0.9999f) return glm::angleAxis(3.14159265f, Across(a));
			const glm::vec3 c = glm::cross(a, b);
			return glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
		}
	}

	HairChains::HairChains(std::shared_ptr<const HairRig> rig) : m_Rig(std::move(rig)), m_Skin(m_Rig->Skin, m_Rig->SkinNormals) {
		m_Points = m_Rig->Points;
		m_Speeds.assign(m_Points.size(), glm::vec3(0.0f));
		m_Room.assign(m_Points.size(), 0.0f);
		if (m_Skin.Empty()) return;
		for (size_t i = 0; i < m_Points.size(); i++) {
			const int near_ = m_Skin.Closest(m_Points[i], m_Skin.Cell() * 2.0f);
			m_Room[i] = near_ < 0 ? m_Skin.Cell() : glm::dot(m_Points[i] - m_Rig->Skin[near_], m_Rig->SkinNormals[near_]);
		}
	}

	void HairChains::Step(const HairPhysics& how, const std::vector<glm::mat4>& roots, const HairForces& forces, float dt) {
		const HairRig& rig = *m_Rig;
		const int joints = rig.Joints, points = joints + 1;
		if (roots.size() != rig.Strands.size() || joints < 1) return;
		const auto rest = [&](size_t strand, int i) { return rig.Points[strand * points + i]; };

		// It was taken elsewhere: it does not cross the scene behind
		bool jumped = !m_Started || m_Roots.size() != roots.size();
		for (size_t s = 0; s < roots.size() && !jumped; s++) {
			const glm::vec3 at = glm::vec3(roots[s] * glm::vec4(rest(s, 0), 1.0f)), was = glm::vec3(m_Roots[s] * glm::vec4(rest(s, 0), 1.0f));
			float length = 0.0f;
			for (int i = 0; i < joints; i++) length += glm::distance(rest(s, i), rest(s, i + 1));
			jumped = glm::distance(at, was) > std::max(length * SizeOf(roots[s]) * 3.0f, 0.5f) + 30.0f * dt || std::abs(SizeOf(roots[s]) / SizeOf(m_Roots[s]) - 1.0f) > 0.2f;
		}
		if (jumped) {
			for (size_t s = 0; s < roots.size(); s++) for (int i = 0; i < points; i++) m_Points[s * points + i] = glm::vec3(roots[s] * glm::vec4(rest(s, i), 1.0f));
			std::fill(m_Speeds.begin(), m_Speeds.end(), glm::vec3(0.0f));
			m_Roots = roots;
			m_Started = true;
			return;
		}
		if (dt <= 0.0f) return;

		const int steps = std::clamp(static_cast<int>(std::ceil(dt / kStep)), 1, kMostSteps);
		const float h = std::min(dt, kMostSteps * kStep) / steps;
		const float stiff = glm::clamp(how.Stiffness, 0.0f, 1.0f);
		const float drag = std::exp(-(0.5f + 9.0f * glm::clamp(how.Damping, 0.0f, 1.0f)) * h);
		const float wind = glm::length(forces.Wind);

		for (size_t s = 0; s < roots.size(); s++) {
			const glm::mat4 &from = m_Roots[s], &to = roots[s];
			const glm::quat turnFrom = TurnOf(from), turnTo = TurnOf(to);
			const float phase = Chance(s, 11) * 6.2831853f;
			// What it has besides its turn: its size, that may be another along each axis, or a mirror
			const glm::mat3 shape = glm::mat3_cast(glm::conjugate(turnTo)) * glm::mat3(to);
			const bool flat = !(std::abs(glm::determinant(shape)) > 1e-18f);
			glm::vec3* p = &m_Points[s * points];
			glm::vec3* v = &m_Speeds[s * points];
			for (int step = 1; step <= steps; step++) {
				const float share = static_cast<float>(step) / steps;
				const glm::quat turn = glm::slerp(turnFrom, turnTo, share);
				const glm::vec3 root = glm::mix(glm::vec3(from * glm::vec4(rest(s, 0), 1.0f)), glm::vec3(to * glm::vec4(rest(s, 0), 1.0f)), share);
				const glm::mat3 now = glm::mat3_cast(turn) * shape, back = flat ? glm::mat3(1.0f) : glm::inverse(now);
				const auto shaped = [&](int i) { return root + now * (rest(s, i) - rest(s, 0)); };
				// It grew hanging as it does: only what gravity does otherwise than then moves it
				const float g = glm::length(forces.Gravity);
				const glm::vec3 pull = (forces.Gravity - turn * glm::vec3(0.0f, -g, 0.0f)) * how.Gravity;
				p[0] = root;
				v[0] = glm::vec3(0.0f);
				glm::quat bent = turn;
				for (int i = 1; i < points; i++) {
					const float along = static_cast<float>(i) / joints;
					const glm::vec3 before = p[i];
					glm::vec3 accel = pull;
					if (wind > 1e-3f && how.Wind > 0.0f) {
						// Gusts go through it with the wind; what is still in the air is dragged by it
						const float gust = 0.65f + 0.35f * std::sin(forces.Time * 2.3f - glm::dot(p[i], forces.Wind) / wind * 1.7f + phase) + 0.2f * std::sin(forces.Time * 7.1f + phase * 3.0f + along * 2.0f);
						accel += (forces.Wind * gust - v[i]) * (how.Wind * 3.0f * along);
					}
					v[i] = (v[i] + accel * h) * drag;
					if (const float speed = glm::length(v[i]); speed > kMostSpeed) v[i] *= kMostSpeed / speed;
					glm::vec3 q = p[i] + v[i] * h;

					// Its shape: each part as it was next to the one before, and a little the whole of it
					const glm::vec3 part = shape * (rest(s, i) - rest(s, i - 1));
					const float length = std::max(glm::length(part), 1e-7f);
					// (springs solved at the end of the step: where they balance does not depend on how long it is. Otherwise hair
					// trembles when the frames are not even)
					const float toPart = Spring(0.4f * stiff * stiff * (1.0f - 0.6f * along) + 0.004f) * h * h, toWhole = Spring(0.12f * stiff * stiff) * h * h;
					q = (q + (p[i - 1] + bent * part) * toPart + shaped(i) * toWhole) / (1.0f + toPart + toWhole);

					const auto stretch = [&] { q = p[i - 1] + Unit(q - p[i - 1], turn * Unit(part)) * length; };
					stretch();
					if (how.Collide) {
						if (!m_Skin.Empty() && !flat) {
							// The skin is still in the space of the root
							const glm::vec3 inside = back * (q - root) + rest(s, 0);
							const float reach = m_Skin.Cell() * 2.0f;
							if (const int near_ = m_Skin.Closest(inside, reach); near_ >= 0) {
								const glm::vec3& normal = rig.SkinNormals[near_];
								const float out = glm::dot(inside - rig.Skin[near_], normal), room = std::min(m_Room[s * points + i], glm::distance(rest(s, i), rest(s, i - 1)) * 0.15f);
								if (out < room) q += now * normal * (room - out);
							}
						}
						if (forces.Collide) forces.Collide(before, q);
						stretch();
					}
					v[i] = (q - before) / h;
					p[i] = q;
					bent = Between(Unit(bent * part), Unit(q - p[i - 1])) * bent;
				}
			}
		}
		m_Roots = roots;
	}

	void HairChains::Matrices(std::vector<glm::mat4>& out) const {
		const HairRig& rig = *m_Rig;
		const int points = rig.Joints + 1;
		out.reserve(out.size() + rig.Matrices());
		for (size_t s = 0; s < rig.Strands.size(); s++) {
			const glm::mat4 root = m_Roots.size() == rig.Strands.size() ? m_Roots[s] : glm::mat4(1.0f);
			glm::mat4 m{ glm::mat3(root) };
			for (int j = 1; j < points; j++) {
				m[3] = glm::vec4(m_Points[s * points + j] - glm::vec3(m * glm::vec4(rig.Points[s * points + j], 0.0f)), 1.0f);
				out.push_back(m);
			}
		}
	}

}
