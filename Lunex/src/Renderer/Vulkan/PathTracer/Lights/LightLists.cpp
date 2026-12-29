#include "stpch.h"
#include "LightLists.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::PathTrace {

	namespace {
		constexpr uint32_t kInner = 1u << 31;
		constexpr uint32_t kSplitAbove = 12;         // local lights of a cell that is not worth cutting
		constexpr uint32_t kMaxDepth = 10;           // (= the loop of light_lists.glsl)
		constexpr float kSmallestCell = 1.0f;
		constexpr uint32_t kLongestList = 2047;      // (11 bits of an entry; the weakest are left out)
		constexpr size_t kMaxWords = 1u << 17;       // (then the cells left stay whole, with longer lists)

		float AsFloat(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
		uint32_t AsWord(float v) { uint32_t u; std::memcpy(&u, &v, 4); return u; }

		// Room given to a light that moves
		float RoomOf(const ListedLight& l) { return std::clamp(l.Reach.Radius * 0.1f, 0.25f, 1.0f); }

		// Whether everything `now` reaches was already listed as `was`
		bool Covers(const ListedLight& was, const ListedLight& now) {
			if (now.Reach.Type != was.Reach.Type) return false;
			if (now.Reach.Type != LightReach::Kind::Sphere) return true;
			// (its power only orders the lists that are looked at in part: a lamp that flickers does not make them again)
			if ((now.Power > 0.0f) != (was.Power > 0.0f) || now.Power > 4.0f * was.Power || was.Power > 4.0f * now.Power) return false;
			const bool still = now.Reach.Center == was.Reach.Center && now.Reach.Radius == was.Reach.Radius;
			if (!still && glm::distance(now.Reach.Center, was.Reach.Center) + now.Reach.Radius > was.Reach.Radius) return false;
			return was.CosCone <= -1.0f || (now.Direction == was.Direction && now.CosCone >= was.CosCone && still);
		}

		// Whether the sphere around a box touches the cone of a light. Only ever wrong by saying yes
		bool InCone(const ListedLight& l, const glm::vec3& center, float radius) {
			const glm::vec3 v = center - l.Reach.Center;
			const float along = glm::dot(v, l.Direction), across = std::sqrt(std::max(glm::dot(v, v) - along * along, 0.0f));
			return along > -radius && l.CosCone * across - along * std::sqrt(std::max(1.0f - l.CosCone * l.CosCone, 0.0f)) <= radius;
		}

		// About what a light gives in a cell, with the falloff of the shaders (punctualLight, lib/lights.glsl)
		float Strength(const ListedLight& l, const glm::vec3& center, const glm::vec3& half) {
			const glm::vec3 v = center - l.Reach.Center;
			const float d2 = std::max(glm::dot(v, v), glm::dot(half, half)), range2 = l.Reach.Radius * l.Reach.Radius;
			const float x = std::min(d2 / range2, 0.99f);   // (it touches the cell: some of it gets there)
			const float fade = 1.0f - x * x;
			return l.Power * fade * fade / d2 / std::max(range2 * 0.01f, 1.0f);
		}

		// A cell of the level that is being cut: its entry, its local lights (a range of the level's list)
		struct Cell { uint32_t Entry, First, Count; glm::vec3 Center; };
	}

	bool LightLists::Update(const std::vector<ListedLight>& lights) {
		if (lights.size() <= kLightsLooked) {
			if (m_Listed.empty()) return false;
			m_Listed.clear();
			m_Moves.clear();
			m_Data.assign(8, 0u);
			m_Version++;
			return true;
		}
		const bool same = lights.size() == m_Listed.size();
		if (!same) m_Moves.assign(lights.size(), 0);
		bool good = same;
		for (size_t i = 0; same && i < lights.size(); i++) {
			if (Covers(m_Listed[i], lights[i])) continue;
			good = false;
			const LightReach& was = m_Listed[i].Reach, & now = lights[i].Reach;
			if (was.Type == now.Type && (was.Center != now.Center || lights[i].Direction != m_Listed[i].Direction)) m_Moves[i] = 1;
		}
		if (good) return false;
		m_Listed = lights;
		for (size_t i = 0; i < m_Listed.size(); i++) {
			if (!m_Moves[i] || m_Listed[i].Reach.Type != LightReach::Kind::Sphere) continue;
			m_Listed[i].Reach.Radius += RoomOf(m_Listed[i]);
			m_Listed[i].CosCone = -1.0f;   // (wherever it turns to)
		}
		m_Version++;
		m_Data.assign(8, 0u);
		Build(m_Listed);
		return true;
	}

	void LightLists::Build(const std::vector<ListedLight>& lights) {
		std::vector<uint32_t> everywhere, listed, nextListed;   // directional lights | local lights of the cells of a level, of the next one
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (uint32_t i = 0; i < lights.size(); i++) {
			const LightReach& r = lights[i].Reach;
			if (r.Type == LightReach::Kind::Everywhere) everywhere.push_back(i);
			if (r.Type != LightReach::Kind::Sphere) continue;
			listed.push_back(i);
			lo = glm::min(lo, r.Center - r.Radius);
			hi = glm::max(hi, r.Center + r.Radius);
		}
		if (listed.empty()) lo = hi = glm::vec3(0.0f);
		// (a little more: what a shader rounds at a border is still inside)
		const glm::vec3 pad = (hi - lo) * 1e-4f + 1e-3f;
		lo -= pad;
		hi += pad;
		const glm::vec3 size = hi - lo;
		for (int a = 0; a < 3; a++) { m_Data[a] = AsWord(lo[a]); m_Data[4 + a] = AsWord(1.0f / size[a]); }

		std::vector<std::pair<float, uint32_t>> order;
		const auto write = [&](uint32_t entry, const uint32_t* local, uint32_t locals, const glm::vec3& center, const glm::vec3& half) {
			const uint32_t always = std::min(static_cast<uint32_t>(everywhere.size()), kLongestList), count = std::min(always + locals, kLongestList);
			m_Data[entry] = static_cast<uint32_t>(m_Data.size()) | (count << 20);
			m_Data.insert(m_Data.end(), everywhere.begin(), everywhere.begin() + always);
			if (count <= kLightsLooked) { m_Data.insert(m_Data.end(), local, local + locals); return; }
			order.clear();
			for (uint32_t k = 0; k < locals; k++) order.push_back({ -Strength(lights[local[k]], center, half), local[k] });
			std::sort(order.begin(), order.end());
			for (uint32_t k = 0; k < count - always; k++) m_Data.push_back(order[k].second);
		};
		write(3, nullptr, 0, lo, size);
		const uint32_t outside = m_Data[3];

		// Level by level, the fullest cells first: when the room ends, those that stay whole are the least full
		std::vector<Cell> level = { { 7, 0, static_cast<uint32_t>(listed.size()), lo + size * 0.5f } }, next;
		std::vector<std::pair<uint32_t, uint32_t>> touched;   // child, light
		bool full = false;
		for (uint32_t depth = 0; !level.empty(); depth++) {
			const glm::vec3 half = size * (0.5f / static_cast<float>(1u << (2 * depth))), cell = half * 0.5f;   // half of this level's cells, whole ones of the next
			const float around = glm::length(cell) * 0.501f;
			const bool smallest = depth >= kMaxDepth || std::max({ half.x, half.y, half.z }) * 2.0f <= kSmallestCell;
			next.clear();
			nextListed.clear();
			std::stable_sort(level.begin(), level.end(), [](const Cell& a, const Cell& b) { return a.Count > b.Count; });
			for (const Cell& c : level) {
				const uint32_t* local = listed.data() + c.First;
				if (full || smallest || c.Count <= kSplitAbove) { write(c.Entry, local, c.Count, c.Center, half); continue; }
				const glm::vec3 corner = c.Center - half;
				uint32_t counts[64] = {};
				touched.clear();
				for (uint32_t n = 0; n < c.Count; n++) {
					const ListedLight& l = lights[local[n]];
					// From the light to every slab of cells, squared (the cells a little bigger than they are)
					float away[3][4];
					for (int a = 0; a < 3; a++) for (int k = 0; k < 4; k++) {
						const float d = std::max(std::abs(corner[a] + (k + 0.5f) * cell[a] - l.Reach.Center[a]) - cell[a] * 0.501f, 0.0f);
						away[a][k] = d * d;
					}
					const float reach = l.Reach.Radius * l.Reach.Radius;
					for (uint32_t k = 0; k < 64; k++) {
						const uint32_t x = k & 3, y = (k >> 2) & 3, z = k >> 4;
						if (away[0][x] + away[1][y] + away[2][z] > reach) continue;
						if (l.CosCone > 0.0f && !InCone(l, corner + (glm::vec3(x, y, z) + 0.5f) * cell, around)) continue;
						touched.push_back({ k, local[n] });
						counts[k]++;
					}
				}
				// Not where it tells almost nothing apart, nor past the room
				full = m_Data.size() + nextListed.size() + touched.size() + 64 * (1 + everywhere.size()) > kMaxWords;
				if (full || touched.size() * 10 > static_cast<size_t>(c.Count) * 64 * 9) { write(c.Entry, local, c.Count, c.Center, half); continue; }
				const uint32_t base = static_cast<uint32_t>(m_Data.size());
				m_Data[c.Entry] = kInner | base;
				m_Data.resize(base + 64, outside);
				uint32_t at[64], first = static_cast<uint32_t>(nextListed.size());
				for (uint32_t k = 0; k < 64; k++) {
					at[k] = first;
					if (counts[k] > 0) next.push_back({ base + k, first, counts[k], corner + (glm::vec3(k & 3, (k >> 2) & 3, k >> 4) + 0.5f) * cell });
					first += counts[k];
				}
				nextListed.resize(first);
				for (const auto& [k, light] : touched) nextListed[at[k]++] = light;
			}
			std::swap(level, next);
			std::swap(listed, nextListed);
		}
	}

	uint32_t LightLists::Find(const glm::vec3& point) const {
		glm::vec3 p = (point - glm::vec3(AsFloat(m_Data[0]), AsFloat(m_Data[1]), AsFloat(m_Data[2]))) * glm::vec3(AsFloat(m_Data[4]), AsFloat(m_Data[5]), AsFloat(m_Data[6]));
		if (glm::any(glm::lessThan(p, glm::vec3(0.0f))) || glm::any(glm::greaterThanEqual(p, glm::vec3(1.0f)))) return m_Data[3];
		uint32_t entry = m_Data[7];
		while (entry & kInner) {
			p *= 4.0f;
			const glm::ivec3 c = glm::min(glm::ivec3(p), 3);
			p -= glm::vec3(c);
			entry = m_Data[(entry & ~kInner) + c.x + 4 * (c.y + 4 * c.z)];
		}
		return entry;
	}

}
