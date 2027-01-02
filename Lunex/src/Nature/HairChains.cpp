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
		glm::vec3 OnSegment(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b) {
			const glm::vec3 d = b - a;
			return a + d * glm::clamp(glm::dot(p - a, d) / std::max(glm::dot(d, d), 1e-12f), 0.0f, 1.0f);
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
		const HairRig& of = *m_Rig;
		const int points = of.Joints + 1;
		m_Points = of.Points;
		m_Speeds.assign(m_Points.size(), glm::vec3(0.0f));
		m_Moved.assign(m_Points.size(), glm::vec3(0.0f));
		m_Room.assign(m_Points.size(), 0.0f);
		if (!m_Skin.Empty()) for (size_t i = 0; i < m_Points.size(); i++) {
			const int near_ = m_Skin.Closest(m_Points[i], m_Skin.Cell() * 2.0f);
			m_Room[i] = near_ < 0 ? m_Skin.Cell() : glm::dot(m_Points[i] - of.Skin[near_], of.SkinNormals[near_]);
		}
		for (const glm::vec3& p : m_Points) for (const HairRig::Limb& limb : of.Limbs) m_LimbRoom.push_back(glm::distance(p, OnSegment(p, limb.A, limb.B)));

		// The neighbours of each joint: the same one or the one before or after of the strands nearest to it, three at most
		if (of.Strands.size() < 2) return;
		std::vector<uint64_t> found;
		for (size_t s = 0; s < of.Strands.size(); s++) for (int i = 1; i < points && !of.Strands[s].Tied; i++) {
			const size_t a = s * points + i;
			std::array<std::pair<float, size_t>, 3> best;
			best.fill({ FLT_MAX, 0 });
			for (size_t t = 0; t < of.Strands.size(); t++) {
				if (t == s || of.Strands[t].Tied) continue;
				std::pair<float, size_t> of_{ FLT_MAX, 0 };
				for (int k = std::max(i - 1, 1); k <= std::min(i + 1, of.Joints); k++) of_ = std::min(of_, { glm::distance(of.Points[a], of.Points[t * points + k]), t * points + k });
				if (of_ < best[2]) { best[2] = of_; std::sort(best.begin(), best.end()); }
			}
			for (const auto& [apart, b] : best) if (apart < FLT_MAX) found.push_back(static_cast<uint64_t>(std::min(a, b)) << 32 | std::max(a, b));
		}
		std::sort(found.begin(), found.end());
		found.erase(std::unique(found.begin(), found.end()), found.end());
		std::vector<int> many(m_Points.size(), 0);
		for (const uint64_t pair : found) { many[pair >> 32]++; many[static_cast<uint32_t>(pair)]++; }
		for (const uint64_t pair : found) {
			const uint32_t a = static_cast<uint32_t>(pair >> 32), b = static_cast<uint32_t>(pair);
			m_Pairs.push_back({ a, b, glm::distance(of.Points[a], of.Points[b]), 1.0f / static_cast<float>(std::max(many[a], many[b])) });
		}
	}

	// As much to one as from the other, so it gives them nothing
	void HairChains::Together(const HairPhysics& how, float h) {
		const float together = glm::clamp(how.Together, 0.0f, 1.0f);
		if (together <= 0.0f) return;
		const float drags = 0.5f * (1.0f - std::exp(-30.0f * together * together * h));
		const float pulls = 900.0f * together * together * h;   // m/s for each meter they are too far or too near
		std::fill(m_Moved.begin(), m_Moved.end(), glm::vec3(0.0f));
		for (size_t k = 0; k < m_Pairs.size(); k++) {
			const Pair& pair = m_Pairs[k];
			glm::vec3 change = (m_Speeds[pair.B] - m_Speeds[pair.A]) * drags;
			const glm::vec3 d = m_Points[pair.B] - m_Points[pair.A];
			const float apart = glm::length(d), rest = m_Apart[k];
			// Near enough they are free. Far from each other they let go
			const float off = apart > rest * 1.15f ? (apart - rest * 1.15f) * glm::clamp(4.0f - apart / std::max(rest, 1e-6f), 0.15f, 1.0f) : std::min(apart - rest * 0.85f, 0.0f);
			if (apart > 1e-6f) change += d / apart * (off * pulls * 0.5f);
			m_Moved[pair.A] += change * pair.Share;
			m_Moved[pair.B] -= change * pair.Share;
		}
		for (size_t i = 0; i < m_Speeds.size(); i++) m_Speeds[i] += m_Moved[i];
	}

	void HairChains::Step(const HairPhysics& how, const std::vector<glm::mat4>& roots, const HairForces& forces, float dt) {
		const HairRig& rig = *m_Rig;
		const int joints = rig.Joints, points = joints + 1;
		if (roots.size() != rig.Strands.size() || joints < 1 || joints > kMostHairJoints) return;
		const auto rest = [&](size_t strand, int i) -> const glm::vec3& { return rig.Points[strand * points + i]; };
		const size_t limbs = forces.Limbs.size() == rig.Limbs.size() ? rig.Limbs.size() : 0;
		const auto limbNow = [&](size_t l, const glm::vec3& p) { return glm::vec3(forces.Limbs[l] * glm::vec4(p, 1.0f)); };

		// It was taken elsewhere: it does not cross the scene behind
		bool jumped = !m_Started || m_Roots.size() != roots.size();
		for (size_t s = 0; s < roots.size() && !jumped; s++) {
			const glm::vec3 at = glm::vec3(roots[s] * glm::vec4(rest(s, 0), 1.0f)), was = glm::vec3(m_Roots[s] * glm::vec4(rest(s, 0), 1.0f));
			float length = 0.0f;
			for (int i = 0; i < joints; i++) length += glm::distance(rest(s, i), rest(s, i + 1));
			jumped = glm::distance(at, was) > std::max(length * SizeOf(roots[s]) * 3.0f, 0.5f) + 30.0f * dt || std::abs(SizeOf(roots[s]) / SizeOf(m_Roots[s]) - 1.0f) > 0.2f;
		}
		if (m_Limbs.size() != limbs || jumped) {
			m_Limbs.resize(limbs);
			for (size_t l = 0; l < limbs; l++) m_Limbs[l] = { limbNow(l, rig.Limbs[l].A), limbNow(l, rig.Limbs[l].B) };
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
		const float stiff = glm::clamp(how.Stiffness, 0.0f, 1.0f), follow = glm::clamp(how.Follow, 0.0f, 1.0f);
		const float drag = std::exp(-(0.8f + 9.0f * glm::clamp(how.Damping, 0.0f, 1.0f)) * h), rubs = std::exp(-25.0f * h);
		const float wind = glm::length(forces.Wind), g = glm::length(forces.Gravity);
		const float size = SizeOf(roots[0]);

		// Where each strand is held at a moment of this frame: its turn, and what it has besides it (its size, that may be another
		// along each axis, or a mirror)
		struct Held { glm::quat From, To; glm::vec3 RootFrom, RootTo; glm::mat3 Shape; bool Flat; };
		std::vector<Held> held(roots.size());
		for (size_t s = 0; s < roots.size(); s++) {
			Held& of = held[s];
			of.From = TurnOf(m_Roots[s]); of.To = TurnOf(roots[s]);
			of.RootFrom = glm::vec3(m_Roots[s] * glm::vec4(rest(s, 0), 1.0f)); of.RootTo = glm::vec3(roots[s] * glm::vec4(rest(s, 0), 1.0f));
			of.Shape = glm::mat3_cast(glm::conjugate(of.To)) * glm::mat3(roots[s]);
			of.Flat = !(std::abs(glm::determinant(of.Shape)) > 1e-18f);
		}
		const auto frame = [&](const Held& of, float share) {
			Frame now;
			now.Turn = glm::slerp(of.From, of.To, share);
			now.Root = glm::mix(of.RootFrom, of.RootTo, share);
			now.Now = glm::mat3_cast(now.Turn) * of.Shape;
			now.Back = of.Flat ? glm::mat3(1.0f) : glm::inverse(now.Now);
			return now;
		};

		const auto shaped = [&](uint32_t i) { return glm::vec3(roots[i / points] * glm::vec4(rig.Points[i], 1.0f)); };
		m_Apart.resize(m_Pairs.size());
		for (size_t k = 0; k < m_Pairs.size(); k++) m_Apart[k] = glm::distance(shaped(m_Pairs[k].A), shaped(m_Pairs[k].B));

		for (int step = 1; step <= steps; step++) {
			Together(how, h);
			const float share = static_cast<float>(step) / steps;
			for (size_t s = 0; s < roots.size(); s++) {
				const Held& of = held[s];
				const Frame was = frame(of, static_cast<float>(step - 1) / steps), now = frame(of, share);
				const glm::quat turned = now.Turn * glm::conjugate(was.Turn);
				const HairRig::Strand& strand = rig.Strands[s];
				const float phase = Chance(s, 11) * 6.2831853f;
				glm::vec3* p = &m_Points[s * points];
				glm::vec3* v = &m_Speeds[s * points];
				// It grew hanging as it does: only what gravity does otherwise than then moves it
				const glm::vec3 pull = (forces.Gravity - now.Turn * glm::vec3(0.0f, -g, 0.0f)) * how.Gravity;
				std::array<glm::vec3, kMostHairJoints + 1> start, taken, part, q;
				std::array<float, kMostHairJoints + 1> length, whole, bend, mass;
				start[0] = q[0] = now.Root;
				taken[0] = glm::vec3(0.0f);
				whole[0] = bend[0] = mass[0] = length[0] = 0.0f;

				// Alone
				for (int i = 1; i < points; i++) {
					const float along = static_cast<float>(i) / joints;
					// What goes with the head has no speed for it: it is how the head moves that is left to it
					const glm::vec3 rigid = now.Root + turned * (p[i] - was.Root) - p[i];
					start[i] = p[i] + rigid * follow;
					taken[i] = rigid * ((1.0f - follow) / h);
					v[i] = taken[i] + (glm::mix(v[i], turned * v[i], follow) - taken[i]) * drag;
					glm::vec3 accel = pull;
					if (how.Wind > 0.0f) {
						// Gusts go through it with the wind, and the air drags what moves in it
						const glm::vec3 air = v[i] + rigid * (follow / h);
						float gust = 0.0f;
						if (wind > 1e-3f) gust = 0.65f + 0.35f * std::sin(forces.Time * 2.3f - glm::dot(p[i], forces.Wind) / wind * 1.7f + phase * 0.35f) + 0.2f * std::sin(forces.Time * 7.1f + phase * 3.0f + along * 2.0f);
						accel += (forces.Wind * gust - air) * (how.Wind * along * (0.4f + 2.6f * std::min(wind, 1.0f)));
					}
					v[i] += accel * h;
					if (const float speed = glm::length(v[i]); speed > kMostSpeed) v[i] *= kMostSpeed / speed;
					q[i] = start[i] + v[i] * h;

					const float hold = glm::clamp(1.0f - (1.0f - strand.Gel) * (1.0f - glm::clamp(strand.Hold * glm::mix(how.HoldRoot, how.HoldTip, along), 0.0f, 1.0f)), 0.0f, 1.0f);
					whole[i] = (Spring(0.1f * stiff * stiff) + 5000.0f * hold * hold / std::max(1.0f - hold, 1e-4f)) * h * h;
					bend[i] = Spring(0.4f * stiff * stiff * (1.0f - 0.6f * along) + 0.004f) * h * h;
					mass[i] = 1.0f / (1.0f + whole[i]);   // (what is held does not give way to what hangs from it)
				}
				// How each part goes on from the one before, as that one is now. (The first one, from the skin)
				std::array<glm::vec3, kMostHairJoints + 1> curve;
				std::array<float, kMostHairJoints + 1> ratio;
				glm::quat bent = now.Turn;
				for (int i = 1; i < points; i++) {
					part[i] = bent * (of.Shape * (rest(s, i) - rest(s, i - 1)));
					length[i] = std::max(glm::length(part[i]), 1e-7f);
					ratio[i] = i > 1 ? length[i] / length[i - 1] : 0.0f;
					curve[i] = i > 1 ? part[i] - Unit(start[i - 1] - start[i - 2], Unit(part[i - 1])) * length[i] : part[i];
					bent = Between(Unit(part[i]), Unit(start[i] - start[i - 1], Unit(part[i]))) * bent;
				}
				// The springs, where they balance at the end of the step. That of a bend is |(p[i] - p[i-1]) - ratio (p[i-1] - p[i-2]) - curve|2:
				// what it does to one part it takes from the other. Five diagonals, by Cholesky
				{
					std::array<std::array<float, 3>, kMostHairJoints + 1> m{};   // of row i: the columns i, i - 1, i - 2
					std::array<glm::vec3, kMostHairJoints + 1> to;
					for (int i = 1; i < points; i++) {
						m[i][0] = 1.0f + whole[i];
						to[i] = q[i] + (now.Root + now.Now * (rest(s, i) - rest(s, 0))) * whole[i];
					}
					for (int i = 1; i < points; i++) {
						const float b = bend[i], middle = -(1.0f + ratio[i]), first = ratio[i];
						glm::vec3 wanted = curve[i];
						if (i == 1) wanted -= now.Root * middle;
						else if (i == 2) wanted -= now.Root * first;
						m[i][0] += b;
						to[i] += wanted * b;
						if (i < 2) continue;
						m[i - 1][0] += b * middle * middle;
						m[i][1] += b * middle;
						to[i - 1] += wanted * (b * middle);
						if (i < 3) continue;
						m[i - 2][0] += b * first * first;
						m[i - 1][1] += b * middle * first;
						m[i][2] += b * first;
						to[i - 2] += wanted * (b * first);
					}
					for (int i = 1; i < points; i++) {
						if (i > 2) m[i][2] /= m[i - 2][0];
						if (i > 1) m[i][1] = (m[i][1] - (i > 2 ? m[i][2] * m[i - 1][1] : 0.0f)) / m[i - 1][0];
						m[i][0] = std::sqrt(std::max(m[i][0] - m[i][1] * m[i][1] - m[i][2] * m[i][2], 1e-9f));
						if (i > 1) to[i] -= to[i - 1] * m[i][1];
						if (i > 2) to[i] -= to[i - 2] * m[i][2];
						to[i] /= m[i][0];
					}
					for (int i = joints; i >= 1; i--) {
						if (i < joints) to[i] -= q[i + 1] * m[i + 1][1];
						if (i + 1 < joints) to[i] -= q[i + 2] * m[i + 2][2];
						q[i] = to[i] / m[i][0];
					}
				}
				// Each part as long as it is: all of them at once, so none pulls more than it is pulled
				const auto lengths = [&](int times) {
					std::array<glm::vec3, kMostHairJoints + 2> way;
					std::array<float, kMostHairJoints + 2> up, to;
					for (int time = 0; time < times; time++) {
						for (int i = 1; i < points; i++) way[i] = Unit(q[i] - q[i - 1], Unit(part[i]));
						up[0] = to[0] = 0.0f;
						for (int i = 1; i < points; i++) {
							const float over = glm::distance(q[i], q[i - 1]) - length[i];
							const float before = i > 1 ? -mass[i - 1] * glm::dot(way[i - 1], way[i]) : 0.0f, next = i < joints ? -mass[i] * glm::dot(way[i], way[i + 1]) : 0.0f;
							const float diagonal = std::max(mass[i - 1] + mass[i] - before * up[i - 1], 1e-6f);
							up[i] = next / diagonal;
							to[i] = (over - before * to[i - 1]) / diagonal;
						}
						for (int i = joints - 1; i >= 1; i--) to[i] -= up[i] * to[i + 1];
						for (int i = 1; i < points; i++) q[i] -= (way[i] * to[i] - (i < joints ? way[i + 1] * to[i + 1] : glm::vec3(0.0f))) * mass[i];
					}
				};
				lengths(2);
				for (int i = 1; i < points; i++) v[i] = (q[i] - start[i]) / h;

				if (how.Collide) {
					// Out of it, and without the speed it went in with
					const auto pushed = [&](int i, const glm::vec3& by, const glm::vec3& its) {
						const float far_ = glm::length(by);
						if (!(far_ > 1e-7f)) return;
						const glm::vec3 normal = by / far_;
						const glm::vec3 speed = v[i] - its;
						const float in = glm::dot(speed, normal);
						// What presses on it does not slide
						const glm::vec3 slid = (speed - normal * in) * h;
						const float slide = glm::length(slid), stays = slide > 1e-9f ? std::min(0.5f * far_ / slide, 1.0f) : 0.0f;
						q[i] += by - slid * stays;
						if (stays >= 1.0f) { v[i] = its + normal * std::max(in, 0.0f); return; }
						v[i] = its + (speed - normal * in) * rubs + normal * std::max(in, 0.0f);
					};
					for (int i = 1; i < points; i++) {
						if (!m_Skin.Empty() && !of.Flat) {
							// The skin is still in the space of the root
							const glm::vec3 inside = now.Back * (q[i] - now.Root) + rest(s, 0);
							if (const int near_ = m_Skin.Closest(inside, m_Skin.Cell() * 2.0f); near_ >= 0) {
								const glm::vec3& normal = rig.SkinNormals[near_];
								const float out = glm::dot(inside - rig.Skin[near_], normal), room = std::min(m_Room[s * points + i], glm::distance(rest(s, i), rest(s, i - 1)) * 0.15f);
								if (out < room) pushed(i, now.Now * normal * (room - out), taken[i]);
							}
						}
						for (size_t l = 0; l < limbs; l++) {
							const glm::vec3 a = limbNow(l, rig.Limbs[l].A), b = limbNow(l, rig.Limbs[l].B);
							const glm::vec3 from = glm::mix(m_Limbs[l][0], a, share), to = glm::mix(m_Limbs[l][1], b, share);
							const glm::vec3 on = OnSegment(q[i], from, to), d = q[i] - on;
							const float far_ = glm::length(d), reach = std::min(rig.Limbs[l].Radius + strand.Width, m_LimbRoom[(s * points + i) * limbs + l]) * size;
							if (far_ >= reach || far_ < 1e-6f) continue;
							const float at = glm::length(to - from) > 1e-6f ? glm::distance(on, from) / glm::length(to - from) : 0.0f;
							const glm::vec3 its = glm::mix(a - m_Limbs[l][0], b - m_Limbs[l][1], at) / dt - (taken[i] * (follow / std::max(1.0f - follow, 1e-3f)));
							pushed(i, d / far_ * (reach - far_), its);
						}
						if (forces.Collide) {
							glm::vec3 out = q[i];
							forces.Collide(p[i], out);
							pushed(i, out - q[i], glm::vec3(0.0f));
						}
					}
					lengths(1);
				}
				// (what is left of their lengths, without a speed for it)
				p[0] = now.Root;
				v[0] = glm::vec3(0.0f);
				for (int i = 1; i < points; i++) p[i] = p[i - 1] + Unit(q[i] - q[i - 1], Unit(part[i])) * length[i];
			}
		}
		m_Roots = roots;
		for (size_t l = 0; l < limbs; l++) m_Limbs[l] = { limbNow(l, rig.Limbs[l].A), limbNow(l, rig.Limbs[l].B) };
	}

	void HairChains::Matrices(std::vector<glm::mat4>& out) const {
		const HairRig& rig = *m_Rig;
		const int points = rig.Joints + 1;
		out.reserve(out.size() + rig.Matrices());
		for (size_t s = 0; s < rig.Strands.size(); s++) {
			const glm::mat4 root = m_Roots.size() == rig.Strands.size() ? m_Roots[s] : glm::mat4(1.0f);
			glm::mat4 m{ glm::mat3(root) };
			glm::quat bent = TurnOf(root);
			const glm::mat3 shape = glm::mat3_cast(glm::conjugate(bent)) * glm::mat3(root);
			for (int j = 1; j < points; j++) {
				if (rig.Strands[s].Whole) {
					const size_t a = s * points + j - 1, b = s * points + std::min(j + 1, points - 1);
					const glm::vec3 was = Unit(bent * (shape * (rig.Points[b] - rig.Points[a])));
					bent = glm::normalize(Between(was, Unit(m_Points[b] - m_Points[a], was)) * bent);
					m = glm::mat4(glm::mat3_cast(bent) * shape);
				}
				m[3] = glm::vec4(m_Points[s * points + j] - glm::vec3(m * glm::vec4(rig.Points[s * points + j], 0.0f)), 1.0f);
				out.push_back(m);
			}
		}
	}

}
