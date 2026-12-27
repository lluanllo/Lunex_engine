#include "stpch.h"
#include "LooseGrains.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr int kMostAtOnce = 40;              // of one push
		constexpr float kLongest = 4.0f;             // seconds that one rolls at most
	}

	float LooseGrains::Random() {
		m_Seed = m_Seed * 1664525u + 1013904223u;
		return static_cast<float>(m_Seed >> 8) / 16777216.0f;
	}

	void LooseGrains::Clear() {
		m_Flying.clear();
		m_Free.clear();
		m_Resting.clear();
		m_FlyingCount = m_RestingCount = 0;
		m_Owed = m_Fallen = m_BuriedAt = 0.0f;
		m_Seed = 1;
	}

	const std::vector<LooseGrains::Grain>& LooseGrains::RestingIn(int tile) const {
		static const std::vector<Grain> none;
		return tile >= 0 && tile < static_cast<int>(m_Resting.size()) ? m_Resting[tile] : none;
	}

	float LooseGrains::Throw(const LooseField& field, const glm::vec2& middle, const glm::vec2& half, const glm::vec2& velocity, float up, float volume) {
		if (volume <= 0.0f || field.Empty()) return 0.0f;
		const float size = std::max(m_Kind.Size, 1e-3f);
		// (as small as most of them are)
		const float one = 0.16f * size * size * size;
		m_Owed += volume;
		int count = static_cast<int>(std::min(m_Owed / one, static_cast<float>(kMostAtOnce)));
		if (count < 1) return 0.0f;
		count = std::min(count, kMostFlying - m_FlyingCount);
		if (count < 1) return std::exchange(m_Owed, 0.0f);
		const float each = std::exchange(m_Owed, 0.0f) / static_cast<float>(count);
		const float speed = glm::length(velocity);
		const float ahead = speed > 0.05f ? std::atan2(velocity.y, velocity.x) : 0.0f;
		for (int i = 0; i < count; i++) {
			int slot;
			if (!m_Free.empty()) { slot = m_Free.back(); m_Free.pop_back(); }
			else { slot = static_cast<int>(m_Flying.size()); m_Flying.emplace_back(); }
			Grain& g = m_Flying[slot];
			g = {};
			// To both sides of where it goes, few straight ahead and none behind
			float way = Random() * 6.2831853f;
			if (speed > 0.05f) way = ahead + (Random() < 0.5f ? -1.0f : 1.0f) * (0.25f + 1.45f * Random());
			const glm::vec2 to(std::cos(way), std::sin(way));
			const glm::vec2 from = middle + to * half * (0.95f + 0.35f * Random());
			// Many small ones, few large
			const float r = Random();
			g.Radius = 0.5f * size * (0.35f + 1.65f * r * r * r);
			float height = 0.0f, thick = 0.0f;
			if (!field.TopAt(from, height, thick)) { m_Owed += each; m_Free.push_back(slot); continue; }
			g.At = { from.x, height + 0.3f * g.Radius, from.y };
			const float out = 0.15f + std::min(speed, 8.0f) * (0.06f + 0.22f * Random());
			g.Velocity = { to.x * out + velocity.x * 0.12f, (0.35f + up) * (0.35f + 0.9f * Random()), to.y * out + velocity.y * 0.12f };
			g.Volume = each;
			g.Turn = Random() * 6.2831853f;
			g.Spin = (Random() - 0.5f) * 14.0f;
			g.Seed = m_Seed;
			g.Alive = true;
			m_FlyingCount++;
		}
		return 0.0f;
	}

	void LooseGrains::Meet(const LooseField& field, const LooseField::Print& print, const glm::vec3& velocity) {
		if (print.Empty() || (!m_FlyingCount && !m_RestingCount)) return;
		const float cell = field.Cell();
		const auto columnAt = [&](const glm::vec3& p, float& under, float& over) {
			const glm::ivec2 c = glm::ivec2(glm::floor(glm::vec2(p.x, p.z) / cell)) - print.From;
			if (c.x < 0 || c.y < 0 || c.x >= print.Size.x || c.y >= print.Size.y) return false;
			const size_t i = static_cast<size_t>(c.y) * print.Size.x + c.x;
			under = print.Under[i];
			over = print.Over[i];
			return under != LooseField::kNothing;
		};
		const glm::vec2 middle = (glm::vec2(print.From) + 0.5f * glm::vec2(print.Size)) * cell;
		if (m_FlyingCount) for (Grain& g : m_Flying) {
			float under, over;
			if (!g.Alive || !columnAt(g.At, under, over) || g.At.y + g.Radius < under || g.At.y - g.Radius > over) continue;
			if (g.At.y > over - 0.35f * (over - under) && g.Velocity.y <= velocity.y) {
				// On top of it: it goes with it, and slides off
				g.At.y = over + g.Radius;
				g.Velocity = { glm::mix(g.Velocity.x, velocity.x, 0.3f), std::max(velocity.y, 0.0f), glm::mix(g.Velocity.z, velocity.z, 0.3f) };
				continue;
			}
			glm::vec2 out = glm::vec2(g.At.x, g.At.z) - middle;
			const float far_ = glm::length(out);
			out = far_ > 1e-4f ? out / far_ : glm::vec2(1.0f, 0.0f);
			g.At.x += out.x * 0.5f * cell;
			g.At.z += out.y * 0.5f * cell;
			g.Velocity.x = velocity.x * 0.8f + out.x * (0.3f + 0.3f * std::abs(velocity.y));
			g.Velocity.z = velocity.z * 0.8f + out.y * (0.3f + 0.3f * std::abs(velocity.y));
			g.Velocity.y = std::max(g.Velocity.y, 0.15f * glm::length(glm::vec2(velocity.x, velocity.z)));
		}
		// Those that lie under it are part of the ground now (their material already was)
		if (!m_RestingCount || m_Resting.empty()) return;
		const glm::ivec2 from = print.From / LooseField::kTile, to = (print.From + print.Size - 1) / LooseField::kTile;
		for (int z = from.y; z <= to.y; z++) for (int x = from.x; x <= to.x; x++) {
			auto& here = m_Resting[static_cast<size_t>(z) * field.TilesAcross() + x];
			m_RestingCount -= static_cast<int>(std::erase_if(here, [&](const Grain& g) {
				float under, over;
				return columnAt(g.At, under, over) && under < g.At.y + g.Radius && over > g.At.y - g.Radius;
			}));
		}
	}

	void LooseGrains::Crush(LooseField& field, const glm::vec2& at, float radius) {
		if (!m_RestingCount || m_Resting.empty()) return;
		const float tile = field.Cell() * LooseField::kTile;
		const glm::ivec2 most(field.TilesAcross() - 1, field.TilesAlong() - 1);
		const glm::ivec2 from = glm::clamp(glm::ivec2(glm::floor((at - radius) / tile)), glm::ivec2(0), most), to = glm::clamp(glm::ivec2(glm::floor((at + radius) / tile)), glm::ivec2(0), most);
		for (int z = from.y; z <= to.y; z++) for (int x = from.x; x <= to.x; x++) {
			const int index = z * field.TilesAcross() + x;
			const auto gone = std::erase_if(m_Resting[index], [&](const Grain& g) { return glm::distance(glm::vec2(g.At.x, g.At.z), at) < radius; });
			if (gone) field.Redraw(index);
			m_RestingCount -= static_cast<int>(gone);
		}
	}

	void LooseGrains::Rest(LooseField& field, Grain& g) {
		const glm::vec2 at(g.At.x, g.At.z);
		field.Drop(at, g.Volume);
		if (Random() >= m_Kind.Stays) return;
		const size_t tiles = static_cast<size_t>(field.TilesAcross()) * field.TilesAlong();
		if (m_Resting.size() != tiles) { m_Resting.assign(tiles, {}); m_RestingCount = 0; }
		const glm::ivec2 t = glm::clamp(glm::ivec2(at / (field.Cell() * LooseField::kTile)), glm::ivec2(0), glm::ivec2(field.TilesAcross(), field.TilesAlong()) - 1);
		const int tile = t.y * field.TilesAcross() + t.x;
		auto& here = m_Resting[tile];
		if (static_cast<int>(here.size()) >= kMostInTile) { here.erase(here.begin()); m_RestingCount--; }
		else if (m_RestingCount >= kMostResting) {
			// (from where there are most)
			size_t most = 0;
			for (size_t i = 1; i < m_Resting.size(); i++) if (m_Resting[i].size() > m_Resting[most].size()) most = i;
			m_Resting[most].erase(m_Resting[most].begin());
			m_RestingCount--;
			field.Redraw(static_cast<int>(most));
		}
		g.Buried = m_Fallen;
		here.push_back(g);
		m_RestingCount++;
		field.Redraw(tile);
	}

	void LooseGrains::Step(LooseField& field, float dt, float gravity) {
		if (!m_FlyingCount || dt <= 0.0f) return;
		const glm::vec2 size = field.Size();
		const float slides = std::tan(glm::radians(std::clamp(field.GetMaterial().Repose * 0.85f, 1.0f, 85.0f)));
		for (size_t i = 0; i < m_Flying.size(); i++) {
			Grain& g = m_Flying[i];
			if (!g.Alive) continue;
			const auto end = [&] { g.Alive = false; m_Free.push_back(static_cast<int>(i)); m_FlyingCount--; };
			g.Age += dt;
			g.Velocity.y -= gravity * dt;
			g.Velocity *= std::max(1.0f - m_Kind.Drag * dt, 0.0f);
			g.At += g.Velocity * dt;
			g.Turn += g.Spin * dt;
			// (out of the field there is nothing for it to lie on: what it carried goes back to the edge)
			if (g.At.x < 0.0f || g.At.z < 0.0f || g.At.x >= size.x || g.At.z >= size.y) {
				field.Drop(glm::clamp(glm::vec2(g.At.x, g.At.z), glm::vec2(0.0f), size - 1e-3f), g.Volume);
				end();
				continue;
			}
			const glm::vec2 at(g.At.x, g.At.z);
			float height = 0.0f, thick = 0.0f;
			field.TopAt(at, height, thick);
			if (g.At.y - 0.35f * g.Radius > height) continue;
			g.At.y = height + 0.35f * g.Radius;
			const float reach = 0.75f * field.Cell();
			float l = height, r = height, b = height, f = height, unused;
			field.TopAt(at - glm::vec2(reach, 0.0f), l, unused);
			field.TopAt(at + glm::vec2(reach, 0.0f), r, unused);
			field.TopAt(at - glm::vec2(0.0f, reach), b, unused);
			field.TopAt(at + glm::vec2(0.0f, reach), f, unused);
			const glm::vec2 slope = glm::vec2(r - l, f - b) / (2.0f * reach);
			const glm::vec3 normal = glm::normalize(glm::vec3(-slope.x, 1.0f, -slope.y));
			const float into = glm::dot(g.Velocity, normal);
			if (into < 0.0f) g.Velocity -= normal * into * (1.0f + (into < -0.8f ? m_Kind.Bounce : 0.0f));
			// It rolls down what is steep, and stops on the rest
			const float steep = glm::length(slope);
			g.Velocity *= std::max(1.0f - (steep > slides ? 1.5f : 9.0f) * dt, 0.0f);
			g.Spin *= std::max(1.0f - 6.0f * dt, 0.0f);
			if (g.Age > kLongest || (steep <= slides && glm::length(g.Velocity) < 0.18f)) { Rest(field, g); end(); }
		}
		if (!m_FlyingCount) { m_Flying.clear(); m_Free.clear(); }
	}

	void LooseGrains::Bury(LooseField& field, float metres) {
		if (metres <= 0.0f) return;
		m_Fallen += metres;
		if (!m_RestingCount || m_Fallen < m_BuriedAt + 0.002f) return;
		m_BuriedAt = m_Fallen;
		for (size_t i = 0; i < m_Resting.size(); i++) {
			const auto gone = std::erase_if(m_Resting[i], [&](const Grain& g) { return Over(g) < -g.Radius; });
			if (gone) field.Redraw(static_cast<int>(i));
			m_RestingCount -= static_cast<int>(gone);
		}
	}

}
