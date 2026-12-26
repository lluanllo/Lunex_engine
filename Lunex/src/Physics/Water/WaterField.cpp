#include "stpch.h"
#include "WaterField.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		float Smooth(float from, float to, float x) {
			const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		}
		float Dot(const std::vector<float>& a, const std::vector<float>& b) {
			double sum = 0.0;
			for (size_t i = 0; i < a.size(); i++) sum += static_cast<double>(a[i]) * b[i];
			return static_cast<float>(sum);
		}
	}

	void WaterField::Build(int across, int along, const glm::vec2& cell, std::vector<float> depth) {
		*this = {};
		m_W = std::max(across, 1);
		m_L = std::max(along, 1);
		m_Cell = glm::max(cell, glm::vec2(1e-3f));
		const size_t n = static_cast<size_t>(m_W) * m_L;
		depth.resize(n, 0.0f);
		m_Depth = std::move(depth);
		for (float& d : m_Depth) d = d > kDry ? d : 0.0f;
		for (auto* f : { &m_Eta, &m_Foam, &m_U, &m_V, &m_OpenU, &m_OpenV, &m_Rest, &m_Churn, &m_Room, &m_RoomTaken, &m_Work }) f->assign(n, 0.0f);
		m_Current.assign(n, glm::vec2(0.0f));
		for (int y = 0; y < m_L; y++)
			for (int x = 0; x < m_W; x++) {
				const size_t i = At(x, y);
				if (!Wet(i)) continue;
				if (x + 1 < m_W && Wet(i + 1)) m_OpenU[i] = 0.5f * (m_Depth[i] + m_Depth[i + 1]);
				if (y + 1 < m_L && Wet(i + m_W)) m_OpenV[i] = 0.5f * (m_Depth[i] + m_Depth[i + m_W]);
			}
	}

	void WaterField::SetCurrent(float speed, const std::vector<float>& slope) {
		m_Flows = std::abs(speed) > 1e-4f;
		m_Quiet = false;
		std::fill(m_Current.begin(), m_Current.end(), glm::vec2(0.0f));
		std::fill(m_Rest.begin(), m_Rest.end(), 0.0f);
		std::fill(m_Churn.begin(), m_Churn.end(), 0.0f);
		if (!m_Flows) return;
		SolveCurrent(speed);
		for (int y = 0; y < m_L; y++) {
			const float fall = slope.empty() ? 0.0f : slope[std::min(static_cast<size_t>(y), slope.size() - 1)];
			const float faster = std::min(std::sqrt(1.0f + 8.0f * std::max(fall, 0.0f)), 4.0f);
			for (int x = 0; x < m_W; x++) {
				const size_t i = At(x, y);
				if (!Wet(i)) continue;
				const float steady = glm::length(m_Current[i]);
				// Bernoulli: where it goes slower than it should it is higher
				const float limit = std::min(0.4f * m_Depth[i], 0.3f);
				m_Rest[i] = std::clamp((speed * speed - steady * steady) / (2.0f * 9.81f), -limit, limit);
				m_Current[i] *= faster;
				const float v = steady * faster;
				const bool bank = (x > 0 && !Wet(i - 1)) || (x + 1 < m_W && !Wet(i + 1)) || (y > 0 && !Wet(i - m_W)) || (y + 1 < m_L && !Wet(i + m_W));
				m_Churn[i] = std::clamp(Smooth(0.6f, 1.6f, v / std::sqrt(9.81f * m_Depth[i])) + (bank ? 0.7f * Smooth(0.6f, 3.0f, v) : 0.0f) + Smooth(0.1f, 0.8f, fall), 0.0f, 1.0f);
			}
		}
	}

	// Its stream function: what flows between two points is their difference, so nothing is lost on the way. The ground
	// lets almost nothing through, which makes the current go round it without looking for the outline of each rock.
	// Conjugate gradients on the corners of the cells
	void WaterField::SolveCurrent(float speed) {
		const int w = m_W + 1, l = m_L + 1;
		const size_t n = static_cast<size_t>(w) * l;
		// How easily it goes through a cell: friction with the bottom holds it back where it is shallow
		float deepest = kDry;
		for (float d : m_Depth) deepest = std::max(deepest, d);
		std::vector<float> ease(m_Depth.size());
		const float closed = deepest * 1e-4f;
		for (size_t i = 0; i < ease.size(); i++) ease[i] = Wet(i) ? std::max(m_Depth[i] * std::sqrt(std::min(m_Depth[i] / (0.35f * deepest), 1.0f)), closed) : closed;
		const auto easeAt = [&](int x, int y) { return ease[At(std::clamp(x, 0, m_W - 1), std::clamp(y, 0, m_L - 1))]; };
		const auto between = [](float a, float b) { return 2.0f * a * b / (a + b); };
		// Weight of each edge of the grid of corners: to the right, and to the next line
		std::vector<float> right(n, 0.0f), next(n, 0.0f), diagonal(n, 0.0f);
		const float alongRatio = m_Cell.y / m_Cell.x;
		double room = 0.0;
		for (int y = 0; y < l; y++)
			for (int x = 0; x < w; x++) {
				const size_t i = static_cast<size_t>(y) * w + x;
				if (x + 1 < w) right[i] = alongRatio / between(easeAt(x, y - 1), easeAt(x, y));
				if (y + 1 < l) next[i] = 1.0f / (alongRatio * between(easeAt(x - 1, y), easeAt(x, y)));
			}
		for (float d : m_Depth) room += d;
		const float flow = speed * static_cast<float>(room / m_L) * m_Cell.x;

		std::vector<float> psi(n), r(n, 0.0f), z(n), p(n, 0.0f), q(n);
		for (int y = 0; y < l; y++) {
			// (to begin with, each line shares it by how easily it goes through)
			double sum = 0.0;
			for (int x = 0; x < m_W; x++) sum += 1.0 / right[static_cast<size_t>(y) * w + x];
			double so = 0.0;
			for (int x = 0; x < w; x++) {
				const size_t i = static_cast<size_t>(y) * w + x;
				psi[i] = static_cast<float>(flow * so / sum);
				if (x < m_W) so += 1.0 / right[i];
				diagonal[i] = right[i] + next[i] + (x > 0 ? right[i - 1] : 0.0f) + (y > 0 ? next[i - w] : 0.0f);
			}
			psi[static_cast<size_t>(y) * w + m_W] = flow;
		}
		// (the banks are fixed: their lines are left out)
		const auto apply = [&](const std::vector<float>& v, std::vector<float>& out) {
			for (int y = 0; y < l; y++) {
				out[static_cast<size_t>(y) * w] = out[static_cast<size_t>(y) * w + m_W] = 0.0f;
				for (int x = 1; x < m_W; x++) {
					const size_t i = static_cast<size_t>(y) * w + x;
					float sum = diagonal[i] * v[i] - right[i] * v[i + 1] - right[i - 1] * v[i - 1];
					if (y > 0) sum -= next[i - w] * v[i - w];
					if (y + 1 < l) sum -= next[i] * v[i + w];
					out[i] = sum;
				}
			}
		};
		apply(psi, r);
		for (float& v : r) v = -v;
		for (size_t i = 0; i < n; i++) z[i] = r[i] / diagonal[i];
		p = z;
		float rz = Dot(r, z);
		const float goal = rz * 1e-7f;
		for (int k = 0; k < 800 && rz > goal && rz > 1e-20f; k++) {
			apply(p, q);
			const float pq = Dot(p, q);
			if (!(pq > 0.0f)) break;
			const float a = rz / pq;
			for (size_t i = 0; i < n; i++) { psi[i] += a * p[i]; r[i] -= a * q[i]; z[i] = r[i] / diagonal[i]; }
			const float before = rz;
			rz = Dot(r, z);
			const float b = rz / before;
			for (size_t i = 0; i < n; i++) p[i] = z[i] + b * p[i];
		}

		const float most = std::abs(speed) * 5.0f;
		for (int y = 0; y < m_L; y++)
			for (int x = 0; x < m_W; x++) {
				const size_t i = At(x, y), c = static_cast<size_t>(y) * w + x;
				if (!Wet(i)) continue;
				const float along = 0.5f * (psi[c + 1] - psi[c] + psi[c + w + 1] - psi[c + w]) / (m_Cell.x * m_Depth[i]);
				const float across = -0.5f * (psi[c + w] - psi[c] + psi[c + w + 1] - psi[c + 1]) / (m_Cell.y * m_Depth[i]);
				glm::vec2 v(across, along);
				if (const float size = glm::length(v); size > most) v *= most / size;
				m_Current[i] = v;
			}
	}

	void WaterField::Calm() {
		for (auto* f : { &m_Eta, &m_Foam, &m_U, &m_V, &m_Room, &m_RoomTaken }) std::fill(f->begin(), f->end(), 0.0f);
		if (m_Flows) m_Eta = m_Rest;
		m_Quiet = !m_Flows;
		m_Touched = false;
	}

	void WaterField::TakeWaves(const WaterField& from) {
		if (from.m_W != m_W || from.m_L != m_L) return;
		for (size_t i = 0; i < m_Depth.size(); i++) {
			if (!Wet(i)) continue;
			m_Eta[i] = std::max(from.m_Eta[i], -0.9f * m_Depth[i]);
			m_Foam[i] = from.m_Foam[i];
			m_RoomTaken[i] = from.m_RoomTaken[i];
			if (m_OpenU[i] > 0.0f) m_U[i] = from.m_U[i];
			if (m_OpenV[i] > 0.0f) m_V[i] = from.m_V[i];
		}
		m_Quiet = false;
		m_Touched = true;
	}

	void WaterField::Advect(float dt) {
		const glm::vec2 toCells = dt / m_Cell;
		const auto carry = [&](std::vector<float>& field, const std::vector<float>* rest) {
			for (int y = 0; y < m_L; y++)
				for (int x = 0; x < m_W; x++) {
					const size_t i = At(x, y);
					if (!Wet(i)) { m_Work[i] = 0.0f; continue; }
					const glm::vec2 wave(0.5f * (m_U[i] + (x > 0 ? m_U[i - 1] : 0.0f)), 0.5f * (m_V[i] + (y > 0 ? m_V[i - m_W] : 0.0f)));
					const glm::vec2 v = (m_Current[i] + wave) * toCells;
					const float px = std::clamp(static_cast<float>(x) - v.x, 0.0f, static_cast<float>(m_W - 1));
					const float py = std::clamp(static_cast<float>(y) - v.y, 0.0f, static_cast<float>(m_L - 1));
					const int x0 = std::min(static_cast<int>(px), std::max(m_W - 2, 0)), y0 = std::min(static_cast<int>(py), std::max(m_L - 2, 0));
					const size_t a = At(x0, y0), b = x0 + 1 < m_W ? a + 1 : a, c = y0 + 1 < m_L ? a + m_W : a, d = c + (b - a);
					const auto get = [&](size_t k) { return Wet(k) ? field[k] - (rest ? (*rest)[k] : 0.0f) : (rest ? field[i] - (*rest)[i] : 0.0f); };
					const float fx = px - static_cast<float>(x0), fy = py - static_cast<float>(y0);
					m_Work[i] = glm::mix(glm::mix(get(a), get(b), fx), glm::mix(get(c), get(d), fx), fy) + (rest ? (*rest)[i] : 0.0f);
				}
			field.swap(m_Work);
		};
		if (m_Flows) {
			carry(m_Eta, &m_Rest);
			carry(m_U, nullptr);
			carry(m_V, nullptr);
		}
		carry(m_Foam, nullptr);
	}

	void WaterField::Blow(const std::vector<Breeze>& breeze, float dt) {
		if (breeze.size() != m_Depth.size()) return;
		// (the wind drags the top of it: a tenth of its speed, in a few seconds. Its gusts are what raises waves)
		constexpr float kDragged = 0.1f, kTakes = 0.7f;
		bool any = false;
		for (size_t i = 0; i < breeze.size(); i++) {
			const Breeze& b = breeze[i];
			if ((b.Blow <= 0.0f && b.Push == glm::vec2(0.0f)) || !Wet(i)) continue;
			const float take = 1.0f - std::exp(-kTakes * b.Blow * dt);
			if (m_OpenU[i] > 0.0f) m_U[i] += b.Push.x * dt + (b.Air.x * kDragged - m_U[i]) * take;
			if (m_OpenV[i] > 0.0f) m_V[i] += b.Push.y * dt + (b.Air.y * kDragged - m_V[i]) * take;
			const float speed = glm::length(b.Air) * b.Blow;
			if (speed > 9.0f) m_Foam[i] = std::min(m_Foam[i] + (speed - 9.0f) * 0.02f * dt, 1.0f);   // white horses
			any = true;
		}
		if (any) m_Quiet = false;
	}

	void WaterField::Step(float dt, const Settings& s) {
		if (m_Depth.empty() || !(dt > 0.0f)) return;
		dt = std::min(dt, 1.0f / 30.0f);
		if (m_Quiet && !m_Touched) return;
		const size_t n = m_Depth.size();
		if (m_Quiet) {
			// What is in it has not moved: nor does the water
			bool moved = false;
			for (size_t i = 0; i < n && !moved; i++) moved = std::abs(m_Room[i] - m_RoomTaken[i]) > 1e-4f && Wet(i);
			if (!moved) {
				std::fill(m_Room.begin(), m_Room.end(), 0.0f);
				m_Touched = std::any_of(m_RoomTaken.begin(), m_RoomTaken.end(), [](float v) { return v != 0.0f; });
				return;
			}
		}

		// Room that bodies take now and did not before: the water goes round them
		if (m_Touched) {
			for (size_t i = 0; i < n; i++) {
				if (m_Room[i] == m_RoomTaken[i] || !Wet(i)) continue;
				// (what is too much for one step is left for the next ones)
				const float change = std::clamp(m_Room[i] - m_RoomTaken[i], -0.5f * m_Depth[i], 0.5f * m_Depth[i]);
				m_Eta[i] += change;
				m_RoomTaken[i] = m_Room[i] == 0.0f && std::abs(m_RoomTaken[i] + change) < 1e-6f ? 0.0f : m_RoomTaken[i] + change;
			}
			std::fill(m_Room.begin(), m_Room.end(), 0.0f);
		}
		m_Touched = std::any_of(m_RoomTaken.begin(), m_RoomTaken.end(), [](float v) { return v != 0.0f; });

		Advect(dt);

		const float keep = std::exp(-s.Damping * dt);
		const float gx = s.Gravity * dt / m_Cell.x, gy = s.Gravity * dt / m_Cell.y;
		// (deeper than this waves would cross more than a cell in a step)
		const float deepest = 0.5f / std::max(s.Gravity * dt * dt * (1.0f / (m_Cell.x * m_Cell.x) + 1.0f / (m_Cell.y * m_Cell.y)), 1e-9f);
		for (size_t i = 0; i < n; i++) m_Work[i] = m_Eta[i] - m_Rest[i];
		const float* h = m_Work.data();
		for (int y = 0; y < m_L; y++) {
			const size_t row = At(0, y);
			for (int x = 0; x + 1 < m_W; x++) { const size_t i = row + x; m_U[i] = m_OpenU[i] > 0.0f ? (m_U[i] - gx * (h[i + 1] - h[i])) * keep : 0.0f; }
			m_U[row + m_W - 1] = 0.0f;
			if (y + 1 < m_L) for (int x = 0; x < m_W; x++) { const size_t i = row + x; m_V[i] = m_OpenV[i] > 0.0f ? (m_V[i] - gy * (h[i + m_W] - h[i])) * keep : 0.0f; }
			else for (int x = 0; x < m_W; x++) m_V[row + x] = 0.0f;
		}
		// Waves of a few cells die soon: the field cannot carry them well, and in water they do too
		constexpr float kShort = 0.03f;
		for (int y = 1; y + 1 < m_L; y++) {
			const size_t row = At(0, y);
			for (int x = 1; x + 1 < m_W; x++) {
				const size_t i = row + x;
				const auto calm = [&](std::vector<float>& v, const std::vector<float>& open) {
					if (open[i] <= 0.0f) return;
					const float round = v[i - 1] + v[i + 1] + v[i - m_W] + v[i + m_W];
					// (a wall is not still water: only what flows is compared)
					const float count = static_cast<float>((open[i - 1] > 0.0f) + (open[i + 1] > 0.0f) + (open[i - m_W] > 0.0f) + (open[i + m_W] > 0.0f));
					v[i] += kShort * (round - count * v[i]);
				};
				calm(m_U, m_OpenU);
				calm(m_V, m_OpenV);
			}
		}
		// The current ruffles it where it breaks: pushes of any sign, so that no water appears
		if (m_Flows && s.Turbulence > 0.0f) {
			for (size_t i = 0; i < n; i++) {
				if (m_Churn[i] < 0.02f) continue;
				m_Random = m_Random * 1664525u + 1013904223u;
				const float a = static_cast<float>((m_Random >> 8) & 0xffff) / 32767.5f - 1.0f;
				const float b = static_cast<float>(m_Random >> 24) / 127.5f - 1.0f;
				const float size = s.Turbulence * m_Churn[i] * glm::length(m_Current[i]) * std::sqrt(dt) * 0.8f;
				if (m_OpenU[i] > 0.0f) m_U[i] += a * size;
				if (m_OpenV[i] > 0.0f) m_V[i] += b * size;
			}
		}
		float liveliest = 0.0f, high = -1e30f, low = 1e30f;
		const float fade = std::exp(-dt / std::max(s.FoamLife, 0.05f));
		for (int y = 0; y < m_L; y++) {
			const size_t row = At(0, y);
			for (int x = 0; x < m_W; x++) {
				const size_t i = row + x;
				if (!Wet(i)) continue;
				const float r = m_U[i] * std::min(m_OpenU[i], deepest), f = m_V[i] * std::min(m_OpenV[i], deepest);
				const float left = x > 0 ? m_U[i - 1] * std::min(m_OpenU[i - 1], deepest) : 0.0f;
				const float back = y > 0 ? m_V[i - m_W] * std::min(m_OpenV[i - m_W], deepest) : 0.0f;
				const float change = -dt * ((r - left) / m_Cell.x + (f - back) / m_Cell.y);
				float eta = m_Eta[i] + change;
				if (!std::isfinite(eta)) { eta = 0.0f; m_U[i] = m_V[i] = 0.0f; }
				m_Eta[i] = std::clamp(eta, -0.9f * m_Depth[i], 0.5f + 0.5f * m_Depth[i]);
				// Foam: where it breaks, and where it is thrown up fast
				const float thrown = std::abs(change) / dt;
				float steep = 0.0f;   // (short waves go up and down as fast without breaking)
				if (thrown > 0.5f) {
					const auto rise = [&](size_t j, float size) { if (Wet(j)) steep = std::max(steep, std::abs(h[j] - h[i]) / size); };
					if (x > 0) rise(i - 1, m_Cell.x);
					if (x + 1 < m_W) rise(i + 1, m_Cell.x);
					if (y > 0) rise(i - m_W, m_Cell.y);
					if (y + 1 < m_L) rise(i + m_W, m_Cell.y);
				}
				const float born = m_Churn[i] * m_Churn[i] * 1.5f + std::max(thrown - 0.5f, 0.0f) * 1.2f * std::clamp((steep - 0.15f) * 4.0f, 0.0f, 1.0f);
				m_Foam[i] = std::min(m_Foam[i] * fade + born * dt, 1.5f);
				high = std::max(high, m_Eta[i]);
				low = std::min(low, m_Eta[i]);
				liveliest = std::max({ liveliest, thrown * 0.1f, m_Foam[i] * 0.02f });
			}
		}
		// Waves that reach an open edge go on out of it
		const auto leave = [&](size_t i, float t) {
			const float k = 1.0f - 0.25f * (1.0f - t) * (1.0f - t);
			m_Eta[i] = m_Rest[i] + (m_Eta[i] - m_Rest[i]) * k;
			m_U[i] *= k; m_V[i] *= k;
		};
		constexpr int kEdge = 10;
		if (s.OpenEnds || s.OpenSides) for (int e = 0; e < std::min(kEdge, m_L / 2); e++)
			for (int x = 0; x < m_W; x++) { leave(At(x, e), static_cast<float>(e) / kEdge); leave(At(x, m_L - 1 - e), static_cast<float>(e) / kEdge); }
		if (s.OpenSides) for (int e = 0; e < std::min(kEdge, m_W / 2); e++)
			for (int y = 0; y < m_L; y++) { leave(At(e, y), static_cast<float>(e) / kEdge); leave(At(m_W - 1 - e, y), static_cast<float>(e) / kEdge); }
		m_Quiet = !m_Flows && liveliest < 2e-4f && high - low < 4e-4f;
	}

	void WaterField::Displace(const glm::vec2& at, float volume) {
		if (m_Depth.empty()) return;
		// Shared by the four cells round it
		const glm::vec2 c = at / m_Cell - 0.5f;
		const int x0 = static_cast<int>(std::floor(c.x)), y0 = static_cast<int>(std::floor(c.y));
		const float fx = c.x - static_cast<float>(x0), fy = c.y - static_cast<float>(y0);
		const float height = volume / (m_Cell.x * m_Cell.y);
		for (int k = 0; k < 4; k++) {
			const int x = x0 + (k & 1), y = y0 + (k >> 1);
			if (x < 0 || y < 0 || x >= m_W || y >= m_L) continue;
			m_Room[At(x, y)] += height * ((k & 1) ? fx : 1.0f - fx) * ((k >> 1) ? fy : 1.0f - fy);
		}
		m_Touched = true;
	}

	void WaterField::Push(const glm::vec2& at, const glm::vec2& impulse) {
		const int x = static_cast<int>(std::floor(at.x / m_Cell.x)), y = static_cast<int>(std::floor(at.y / m_Cell.y));
		if (x < 0 || y < 0 || x >= m_W || y >= m_L || !Wet(At(x, y)) || !std::isfinite(impulse.x + impulse.y)) return;
		const size_t i = At(x, y);
		// (shared by both sides of the cell; never more than a jerk of 1 m/s)
		const glm::vec2 v = glm::clamp(impulse / (m_Cell.x * m_Cell.y * m_Depth[i]), glm::vec2(-1.0f), glm::vec2(1.0f)) * 0.5f;
		if (m_OpenU[i] > 0.0f) m_U[i] += v.x;
		if (x > 0 && m_OpenU[i - 1] > 0.0f) m_U[i - 1] += v.x;
		if (m_OpenV[i] > 0.0f) m_V[i] += v.y;
		if (y > 0 && m_OpenV[i - m_W] > 0.0f) m_V[i - m_W] += v.y;
		m_Quiet = false;
	}

	void WaterField::Splash(const glm::vec2& at, float radius, float height, float foam) {
		const float r = std::max(radius, std::max(m_Cell.x, m_Cell.y));
		const glm::ivec2 a = glm::max(glm::ivec2(glm::floor((at - r) / m_Cell)), glm::ivec2(0)), b = glm::min(glm::ivec2(glm::floor((at + r) / m_Cell)), glm::ivec2(m_W, m_L) - 1);
		for (int y = a.y; y <= b.y; y++)
			for (int x = a.x; x <= b.x; x++) {
				const size_t i = At(x, y);
				const float d = glm::length((glm::vec2(x, y) + 0.5f) * m_Cell - at) / r;
				if (d >= 1.0f || !Wet(i)) continue;
				const float k = (1.0f - d * d) * (1.0f - d * d);
				m_Eta[i] = std::clamp(m_Eta[i] + height * k, -0.9f * m_Depth[i], 0.5f + 0.5f * m_Depth[i]);
				m_Foam[i] = std::min(m_Foam[i] + foam * k, 1.5f);
			}
		m_Quiet = false;
	}

	float WaterField::Blend(const std::vector<float>& field, const glm::vec2& at) const {
		if (m_Depth.empty()) return 0.0f;
		const glm::vec2 c = glm::clamp(at / m_Cell - 0.5f, glm::vec2(0.0f), glm::vec2(m_W - 1, m_L - 1));
		const int x = std::min(static_cast<int>(c.x), std::max(m_W - 2, 0)), y = std::min(static_cast<int>(c.y), std::max(m_L - 2, 0));
		const glm::vec2 f = c - glm::vec2(x, y);
		// (the ground says nothing about the water next to it)
		float sum = 0.0f, weight = 0.0f;
		for (int k = 0; k < 4; k++) {
			const int px = std::min(x + (k & 1), m_W - 1), py = std::min(y + (k >> 1), m_L - 1);
			const size_t i = At(px, py);
			if (!Wet(i)) continue;
			const float w = ((k & 1) ? f.x : 1.0f - f.x) * ((k >> 1) ? f.y : 1.0f - f.y) + 1e-5f;
			sum += field[i] * w;
			weight += w;
		}
		return weight > 0.0f ? sum / weight : 0.0f;
	}

	float WaterField::Height(const glm::vec2& at) const { return Blend(m_Eta, at); }
	float WaterField::Foam(const glm::vec2& at) const { return Blend(m_Foam, at); }

	float WaterField::Depth(const glm::vec2& at) const {
		if (m_Depth.empty()) return 0.0f;
		const glm::ivec2 c = glm::clamp(glm::ivec2(at / m_Cell), glm::ivec2(0), glm::ivec2(m_W, m_L) - 1);
		return m_Depth[At(c.x, c.y)];
	}

	glm::vec2 WaterField::Velocity(const glm::vec2& at) const {
		if (m_Depth.empty()) return glm::vec2(0.0f);
		const glm::ivec2 c = glm::clamp(glm::ivec2(at / m_Cell), glm::ivec2(0), glm::ivec2(m_W, m_L) - 1);
		const size_t i = At(c.x, c.y);
		return m_Current[i] + 0.5f * glm::vec2(m_U[i] + (c.x > 0 ? m_U[i - 1] : 0.0f), m_V[i] + (c.y > 0 ? m_V[i - m_W] : 0.0f));
	}

	double WaterField::Volume() const {
		double sum = 0.0;
		for (float e : m_Eta) sum += e;
		return sum * m_Cell.x * m_Cell.y;
	}

}
