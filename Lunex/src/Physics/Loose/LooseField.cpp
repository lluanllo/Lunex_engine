#include "stpch.h"
#include "LooseField.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr uint8_t kAwakeSteps = 12;
		constexpr float kThin = 1e-4f;               // metres: less than this is nothing
		constexpr float kSlack = 0.02f;              // of a cell: a slope this much over its angle stays

		constexpr float kStirs = 0.025f;             // metres that arrive in a cell and leave it all lumps

		float Fract(float v) { return v - std::floor(v); }
		// The nearest whole number, of small ones (lround is a call, and the wind asks for millions)
		int Near(float v) { return static_cast<int>(v + 4096.5f) - 4096; }
	}

	void LooseField::Make(int across, int along, float cell, std::vector<float> bed, std::vector<float> thick, const Material& material) {
		m_Across = std::max(across, 1);
		m_Along = std::max(along, 1);
		m_Cell = std::max(cell, 1e-3f);
		m_Of = material;
		const size_t count = static_cast<size_t>(m_Across) * m_Along;
		m_Bed = std::move(bed);
		m_Thick = std::move(thick);
		m_Bed.resize(count, 0.0f);
		m_Thick.resize(count, 0.0f);
		for (float& t : m_Thick) t = std::max(t, 0.0f);
		m_Mass = m_Thick;
		m_Roof.assign(count, kNothing);
		m_Tall.assign(count, -kNothing);
		m_Stirred.assign(count, 0.0f);
		m_Blocked.clear();
		m_Tiles = (glm::ivec2(m_Across, m_Along) + kTile - 1) / kTile;
		m_Awake.assign(static_cast<size_t>(m_Tiles.x) * m_Tiles.y, 0);
		m_Changed.assign(m_Awake.size(), 1);
		m_AwakeCount = 0;
		m_NextFall = m_NextBlown = 0;
		m_NoGround = -kNothing;
		m_FallShare.clear();
	}

	std::vector<float> LooseField::BedOf(const std::vector<glm::vec3>& corners, int across, int along, float cell, float lowest, float highest) {
		std::vector<float> bed(static_cast<size_t>(across) * along, lowest);
		for (size_t t = 0; t + 2 < corners.size(); t += 3) {
			const glm::vec3 &a = corners[t], &b = corners[t + 1], &c = corners[t + 2];
			const glm::vec3 min = glm::min(a, glm::min(b, c)), max = glm::max(a, glm::max(b, c));
			if (min.y > highest || max.y < lowest) continue;
			const float area = (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
			if (std::abs(area) < 1e-10f) continue;
			const int x0 = static_cast<int>(std::ceil(std::max(min.x / cell - 0.5f, 0.0f))), x1 = static_cast<int>(std::floor(std::min(max.x / cell - 0.5f, static_cast<float>(across - 1))));
			const int z0 = static_cast<int>(std::ceil(std::max(min.z / cell - 0.5f, 0.0f))), z1 = static_cast<int>(std::floor(std::min(max.z / cell - 0.5f, static_cast<float>(along - 1))));
			for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
				const float px = (static_cast<float>(x) + 0.5f) * cell - a.x, pz = (static_cast<float>(z) + 0.5f) * cell - a.z;
				const float v = (px * (c.z - a.z) - pz * (c.x - a.x)) / area, w = ((b.x - a.x) * pz - (b.z - a.z) * px) / area;
				if (v < -1e-4f || w < -1e-4f || v + w > 1.0001f) continue;
				const float y = a.y + v * (b.y - a.y) + w * (c.y - a.y);
				float& at = bed[static_cast<size_t>(z) * across + x];
				if (y <= highest) at = std::max(at, y);
			}
		}
		return bed;
	}

	void LooseField::SetBed(const std::vector<float>& bed) {
		if (bed.size() != m_Bed.size()) return;
		for (int z = 0; z < m_Along; z++) for (int x = 0; x < m_Across; x++) {
			const size_t i = Index(x, z);
			if (std::abs(m_Bed[i] - bed[i]) < 1e-4f) continue;
			m_Bed[i] = bed[i];
			Touch(x, z);
		}
	}

	void LooseField::WakeAll() { std::fill(m_Awake.begin(), m_Awake.end(), kAwakeSteps); }

	void LooseField::Touch(int x, int z, uint8_t steps) {
		const int tx = x / kTile, tz = z / kTile, ox = x % kTile, oz = z % kTile;
		m_Changed[static_cast<size_t>(tz) * m_Tiles.x + tx] = 1;
		uint8_t& awake = m_Awake[static_cast<size_t>(tz) * m_Tiles.x + tx];
		awake = std::max(awake, steps);
		// (the edge that the next ones share is smoothed with this cell)
		const int sx = ox >= kTile - 2 && tx + 1 < m_Tiles.x ? 1 : 0, sz = oz >= kTile - 2 && tz + 1 < m_Tiles.y ? 1 : 0;
		for (int dz = 0; dz <= sz; dz++) for (int dx = 0; dx <= sx; dx++) m_Changed[static_cast<size_t>(tz + dz) * m_Tiles.x + tx + dx] = 1;
		// (those next to it draw this cell too, and take what slides)
		const int fx = ox == 0 ? -1 : 0, lx = ox == kTile - 1 ? 1 : 0, fz = oz == 0 ? -1 : 0, lz = oz == kTile - 1 ? 1 : 0;
		if (!(fx | lx | fz | lz)) return;
		for (int dz = fz; dz <= lz; dz++) for (int dx = fx; dx <= lx; dx++) {
			const int nx = tx + dx, nz = tz + dz;
			if (nx < 0 || nz < 0 || nx >= m_Tiles.x || nz >= m_Tiles.y) continue;
			m_Changed[static_cast<size_t>(nz) * m_Tiles.x + nx] = 1;
			uint8_t& next = m_Awake[static_cast<size_t>(nz) * m_Tiles.x + nx];
			next = std::max(next, steps);
		}
	}

	std::vector<int> LooseField::TakeChanged() {
		std::vector<int> out;
		for (size_t i = 0; i < m_Changed.size(); i++) if (std::exchange(m_Changed[i], uint8_t{ 0 })) out.push_back(static_cast<int>(i));
		return out;
	}

	// ========================================================================
	// HOW PACKED, HOW MUCH IT HOLDS
	// ========================================================================

	float LooseField::PackedOf(size_t i) const {
		if (m_Mass[i] < kThin || m_Of.Packs <= 0.0f) return 0.0f;
		return std::clamp((1.0f - m_Thick[i] / m_Mass[i]) / m_Of.Packs, 0.0f, 1.0f);
	}

	// Loose, its strength; more and more as it packs, without end when it can pack no more
	float LooseField::HoldsNow(size_t i) const { return m_Of.Strength * std::pow(std::max(1.0f - PackedOf(i), 1e-3f), -1.5f); }

	float LooseField::ThickUnder(size_t i, float pressure) const {
		if (pressure <= m_Of.Strength) return m_Thick[i];
		const float packed = 1.0f - std::pow(m_Of.Strength / pressure, 1.0f / 1.5f);
		return std::min(m_Thick[i], m_Mass[i] * (1.0f - m_Of.Packs * packed));
	}

	float LooseField::HoldsAt(int x, int z, float pressure) const { const size_t i = Index(x, z); return m_Bed[i] + ThickUnder(i, pressure); }

	bool LooseField::TopAt(const glm::vec2& at, float& height, float& thick) const {
		if (Empty()) return false;
		const glm::vec2 p = at / m_Cell - 0.5f;
		if (p.x < -0.5f || p.y < -0.5f || p.x > static_cast<float>(m_Across) - 0.5f || p.y > static_cast<float>(m_Along) - 0.5f) return false;
		const glm::ivec2 a = glm::clamp(glm::ivec2(glm::floor(p)), glm::ivec2(0), glm::ivec2(m_Across, m_Along) - 1), b = glm::min(a + 1, glm::ivec2(m_Across, m_Along) - 1);
		const glm::vec2 f = glm::clamp(p - glm::vec2(a), glm::vec2(0.0f), glm::vec2(1.0f));
		const auto mix = [&](auto&& of) { return glm::mix(glm::mix(of(a.x, a.y), of(b.x, a.y), f.x), glm::mix(of(a.x, b.y), of(b.x, b.y), f.x), f.y); };
		height = mix([&](int x, int z) { return Top(x, z); });
		thick = mix([&](int x, int z) { return Thick(x, z); });
		return true;
	}

	double LooseField::Mass() const {
		double sum = 0.0;
		for (float m : m_Mass) sum += m;
		return sum * m_Cell * m_Cell;
	}

	// ========================================================================
	// WHAT TOUCHES IT
	// ========================================================================

	bool LooseField::Cover(const std::vector<glm::vec3>& corners, Print& out) const {
		out.Size = glm::ivec2(0);
		if (corners.size() < 3 || Empty()) return false;
		glm::vec2 lo(kNothing), hi(-kNothing);
		for (const glm::vec3& c : corners) { lo = glm::min(lo, glm::vec2(c.x, c.z)); hi = glm::max(hi, glm::vec2(c.x, c.z)); }
		const glm::vec2 limit = Size();
		if (lo.x > limit.x || lo.y > limit.y || hi.x < 0.0f || hi.y < 0.0f) return false;
		const glm::ivec2 from = glm::clamp(glm::ivec2(glm::ceil(glm::max(lo, glm::vec2(0.0f)) / m_Cell - 0.5f)), glm::ivec2(0), glm::ivec2(m_Across, m_Along) - 1);
		const glm::ivec2 to = glm::clamp(glm::ivec2(glm::floor(glm::min(hi, limit) / m_Cell - 0.5f)), glm::ivec2(0), glm::ivec2(m_Across, m_Along) - 1);
		out.From = from;
		out.Size = glm::max(to - from + 1, glm::ivec2(1));
		out.Under.assign(static_cast<size_t>(out.Size.x) * out.Size.y, kNothing);
		out.Over.assign(out.Under.size(), kNothing);
		bool any = false;
		const auto put = [&](int x, int z, float y) {
			const size_t i = static_cast<size_t>(z - from.y) * out.Size.x + (x - from.x);
			out.Under[i] = std::min(out.Under[i], y);
			out.Over[i] = out.Over[i] == kNothing ? y : std::max(out.Over[i], y);
			any = true;
		};
		for (size_t t = 0; t + 2 < corners.size(); t += 3) {
			const glm::vec3 &a = corners[t], &b = corners[t + 1], &c = corners[t + 2];
			const float area = (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
			if (std::abs(area) < 1e-10f) continue;   // (seen on edge)
			const glm::vec3 min = glm::min(a, glm::min(b, c)), max = glm::max(a, glm::max(b, c));
			const int x0 = std::max(static_cast<int>(std::ceil(min.x / m_Cell - 0.5f)), from.x), x1 = std::min(static_cast<int>(std::floor(max.x / m_Cell - 0.5f)), from.x + out.Size.x - 1);
			const int z0 = std::max(static_cast<int>(std::ceil(min.z / m_Cell - 0.5f)), from.y), z1 = std::min(static_cast<int>(std::floor(max.z / m_Cell - 0.5f)), from.y + out.Size.y - 1);
			for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
				const float px = (static_cast<float>(x) + 0.5f) * m_Cell - a.x, pz = (static_cast<float>(z) + 0.5f) * m_Cell - a.z;
				const float v = (px * (c.z - a.z) - pz * (c.x - a.x)) / area, w = ((b.x - a.x) * pz - (b.z - a.z) * px) / area;
				if (v < -1e-4f || w < -1e-4f || v + w > 1.0001f) continue;
				put(x, z, a.y + v * (b.y - a.y) + w * (c.y - a.y));
			}
		}
		if (!any) {
			// Smaller than a cell: the one it is in
			float low = kNothing, high = -kNothing;
			glm::vec2 middle(0.0f);
			for (const glm::vec3& c : corners) { low = std::min(low, c.y); high = std::max(high, c.y); middle += glm::vec2(c.x, c.z); }
			const glm::ivec2 at(glm::floor(middle / static_cast<float>(corners.size()) / m_Cell));
			if (at.x < 0 || at.y < 0 || at.x >= m_Across || at.y >= m_Along) { out.Size = glm::ivec2(0); return false; }
			out.From = at;
			out.Size = glm::ivec2(1);
			out.Under.assign(1, low);
			out.Over.assign(1, high);
		}
		return true;
	}

	void LooseField::Add(size_t i, float mass) {
		// (it lands as packed as what is there: half way between that and loose)
		const float ratio = m_Mass[i] > kThin ? 0.5f + 0.5f * m_Thick[i] / m_Mass[i] : 1.0f;
		m_Mass[i] += mass;
		m_Thick[i] += mass * ratio;
		m_Stirred[i] = std::min(m_Stirred[i] + mass / kStirs, 1.0f);
	}

	// Takes it down to `thick`. What it cannot pack, and the share that goes to the sides, has to go somewhere else
	float LooseField::Lower(size_t i, float thick, float toSides) {
		thick = std::max(thick, 0.0f);
		const float before = m_Thick[i];
		if (thick >= before) return 0.0f;
		const float ratio = m_Mass[i] > kThin ? before / m_Mass[i] : 1.0f;
		float out = (before - thick) * toSides / std::max(ratio, 1e-3f);
		out = std::max(out, m_Mass[i] - thick / std::max(1.0f - m_Of.Packs, 1e-3f));
		out = std::clamp(out, 0.0f, m_Mass[i]);
		m_Mass[i] -= out;
		m_Thick[i] = std::min(thick, m_Mass[i]);
		if (m_Thick[i] < kThin) { out += m_Mass[i]; m_Mass[i] = m_Thick[i] = 0.0f; }
		return out;
	}

	void LooseField::Spread(const Print& print, float mass, const glm::vec2& velocity) {
		if (mass <= 0.0f) return;
		// Round it, up to two cells away, more where it goes to
		struct Place { size_t Cell; float Share; int X, Z; };
		std::vector<Place> places;
		float sum = 0.0f;
		const auto covers = [&](int x, int z) {
			const glm::ivec2 p = glm::ivec2(x, z) - print.From;
			if (p.x < 0 || p.y < 0 || p.x >= print.Size.x || p.y >= print.Size.y) return false;
			const size_t i = static_cast<size_t>(p.y) * print.Size.x + p.x;
			return print.Under[i] != kNothing && print.Under[i] < Top(x, z) + 1e-3f;
		};
		const glm::vec2 middle = glm::vec2(print.From) + 0.5f * glm::vec2(print.Size);
		const float speed = glm::length(velocity);
		for (int reach = 1; reach <= 3 && places.empty(); reach++) {
			const glm::ivec2 from = glm::max(print.From - 2 * reach, glm::ivec2(0)), to = glm::min(print.From + print.Size + 2 * reach, glm::ivec2(m_Across, m_Along));
			for (int z = from.y; z < to.y; z++) for (int x = from.x; x < to.x; x++) {
				if (covers(x, z) || m_Roof[Index(x, z)] < Top(x, z) + 1e-3f) continue;
				// Next to something it covers?
				float near_ = 0.0f;
				for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++)
					if (x + dx >= 0 && z + dz >= 0 && x + dx < m_Across && z + dz < m_Along && covers(x + dx, z + dz)) near_ = std::max(near_, 1.0f / static_cast<float>(dx * dx + dz * dz));
				if (near_ <= 0.0f && reach < 3) continue;
				float share = near_ + (reach == 3 ? 0.1f : 0.0f);
				if (speed > 0.05f) {
					const glm::vec2 way = glm::vec2(x, z) + 0.5f - middle;
					const float ahead = glm::dot(way, velocity) / (std::max(glm::length(way), 1e-3f) * speed);
					share *= 0.15f + 2.0f * std::max(ahead, 0.0f);
				}
				places.push_back({ Index(x, z), share, x, z });
				sum += share;
			}
		}
		if (places.empty() || sum <= 0.0f) {
			// (walls all round: it stays under)
			for (int z = 0; z < print.Size.y; z++) for (int x = 0; x < print.Size.x; x++)
				if (print.Under[static_cast<size_t>(z) * print.Size.x + x] != kNothing) { m_Mass[Index(print.From.x + x, print.From.y + z)] += mass; return; }
			return;
		}
		for (const Place& p : places) { Add(p.Cell, mass * p.Share / sum); Touch(p.X, p.Z); }
	}

	LooseField::Pressed LooseField::Press(const Print& print, const glm::vec2& velocity) {
		Pressed done;
		if (print.Empty()) return done;
		float out = 0.0f;
		const float area = m_Cell * m_Cell;
		// What goes through it throws it aside, more the faster it goes: a foot packs the snow, a ski ploughs it
		constexpr float kPloughed = 0.7f, kPloughs = 2.5f;   // share of it; metres per second
		const float toSides = std::max(m_Of.ToSides, glm::mix(m_Of.ToSides, kPloughed, std::min(glm::length(velocity) / kPloughs, 1.0f)));
		for (int z = 0; z < print.Size.y; z++) for (int x = 0; x < print.Size.x; x++) {
			const size_t p = static_cast<size_t>(z) * print.Size.x + x;
			if (print.Under[p] == kNothing) continue;
			const int cx = print.From.x + x, cz = print.From.y + z;
			const size_t i = Index(cx, cz);
			const float top = m_Bed[i] + m_Thick[i];
			// (buried: what is over it stays there)
			if (print.Under[p] >= top - 1e-5f || print.Over[p] < top - 0.02f || m_Thick[i] <= 0.0f) continue;
			const float before = m_Thick[i], held = HoldsNow(i);
			out += Lower(i, print.Under[p] - m_Bed[i], toSides);
			const float gone = before - m_Thick[i];
			done.Volume += gone * area;
			done.Work += gone * area * held;
			if (gone > kThin) { Touch(cx, cz); m_Stirred[i] *= 0.5f; }   // (what pressed it leaves it smooth)
		}
		const float broken = out * std::clamp(m_Of.Breaks, 0.0f, 1.0f);
		done.Broken = broken * area;
		Spread(print, out - broken, velocity);
		return done;
	}

	void LooseField::Contacts(const Print& print, size_t most, std::vector<Contact>& out) const {
		out.clear();
		if (print.Empty()) return;
		int step = 1;
		while (static_cast<size_t>((print.Size.x + step - 1) / step) * ((print.Size.y + step - 1) / step) > std::max<size_t>(most, 1)) step++;
		const float area = m_Cell * m_Cell * static_cast<float>(step * step);
		// (never one line of cells along its edge)
		const int first = step / 2;
		for (int z = std::min(first, print.Size.y - 1); z < print.Size.y; z += step) for (int x = std::min(first, print.Size.x - 1); x < print.Size.x; x += step) {
			const size_t p = static_cast<size_t>(z) * print.Size.x + x;
			if (print.Under[p] == kNothing) continue;
			const int cx = print.From.x + x, cz = print.From.y + z;
			const size_t i = Index(cx, cz);
			const float top = m_Bed[i] + m_Thick[i];
			if (m_Thick[i] < 2e-3f || print.Under[p] > top + 5e-3f) continue;
			Contact c;
			c.At = (glm::vec2(cx, cz) + 0.5f) * m_Cell;
			c.Height = std::min(top, print.Under[p]);
			c.Gap = print.Under[p] - top;
			c.Area = area;
			c.Holds = HoldsNow(i);
			// The underside of the thing, that is the shape the material took
			const auto at = [&](int dx, int dz) {
				const int nx = x + dx, nz = z + dz;
				if (nx < 0 || nz < 0 || nx >= print.Size.x || nz >= print.Size.y) return print.Under[p];
				const float u = print.Under[static_cast<size_t>(nz) * print.Size.x + nx];
				return u == kNothing ? print.Under[p] : u;
			};
			c.Normal = glm::normalize(glm::vec3((at(-1, 0) - at(1, 0)) / (2.0f * m_Cell), 1.0f, (at(0, -1) - at(0, 1)) / (2.0f * m_Cell)));
			out.push_back(c);
		}
	}

	LooseField::Pressed LooseField::Step(const glm::vec2& at, const glm::vec2& forward, const glm::vec2& half, float height, float pressure) {
		Pressed done;
		if (Empty()) return done;
		const glm::vec2 f = glm::length(forward) > 1e-4f ? glm::normalize(forward) : glm::vec2(0.0f, 1.0f), s(f.y, -f.x);
		const float reach = std::max(half.x, half.y);
		Print print;
		const glm::ivec2 from = glm::max(glm::ivec2(glm::floor((at - reach) / m_Cell)), glm::ivec2(0)), to = glm::min(glm::ivec2(glm::ceil((at + reach) / m_Cell)), glm::ivec2(m_Across, m_Along) - 1);
		if (from.x > to.x || from.y > to.y) return done;
		print.From = from;
		print.Size = to - from + 1;
		print.Under.assign(static_cast<size_t>(print.Size.x) * print.Size.y, kNothing);
		for (int z = 0; z < print.Size.y; z++) for (int x = 0; x < print.Size.x; x++) {
			const glm::vec2 d = (glm::vec2(from + glm::ivec2(x, z)) + 0.5f) * m_Cell - at;
			// (a sole narrower than a cell still leaves its line)
			const glm::vec2 q(glm::dot(d, s) / std::max(half.x, 0.55f * m_Cell), glm::dot(d, f) / std::max(half.y, 0.55f * m_Cell));
			if (glm::dot(q, q) > 1.0f) continue;
			const size_t i = Index(from.x + x, from.y + z);
			print.Under[static_cast<size_t>(z) * print.Size.x + x] = std::max(height, m_Bed[i] + ThickUnder(i, pressure));
		}
		print.Over.assign(print.Under.size(), kNothing);
		return Press(print, glm::vec2(0.0f));
	}

	void LooseField::Drop(const glm::vec2& at, float volume) {
		if (Empty() || volume <= 0.0f) return;
		// (between the four cells that are nearest: no steps)
		const glm::vec2 p = at / m_Cell - 0.5f;
		const glm::ivec2 a(glm::floor(p));
		const glm::vec2 f = p - glm::vec2(a);
		for (int k = 0; k < 4; k++) {
			const int x = std::clamp(a.x + (k & 1), 0, m_Across - 1), z = std::clamp(a.y + (k >> 1), 0, m_Along - 1);
			const float share = ((k & 1) ? f.x : 1.0f - f.x) * ((k >> 1) ? f.y : 1.0f - f.y);
			if (share <= 0.0f) continue;
			Add(Index(x, z), volume * share / (m_Cell * m_Cell));
			Touch(x, z);
		}
	}

	float LooseField::Dig(const glm::vec2& at, float radius, float depth, float* broken) {
		if (Empty() || radius <= 0.0f || depth <= 0.0f) return 0.0f;
		const float reach = radius * 1.8f;
		const glm::ivec2 from = glm::max(glm::ivec2(glm::floor((at - reach) / m_Cell)), glm::ivec2(0)), to = glm::min(glm::ivec2(glm::ceil((at + reach) / m_Cell)), glm::ivec2(m_Across, m_Along) - 1);
		float out = 0.0f, sum = 0.0f;
		std::vector<std::pair<glm::ivec2, float>> rim;
		for (int z = from.y; z <= to.y; z++) for (int x = from.x; x <= to.x; x++) {
			const float r = glm::length((glm::vec2(x, z) + 0.5f) * m_Cell - at) / radius;
			const size_t i = Index(x, z);
			if (r < 1.0f) {
				const float down = std::min(depth * (1.0f - r * r), m_Thick[i]);
				if (down <= kThin) continue;
				const float share = down / m_Thick[i], mass = m_Mass[i] * share;
				m_Mass[i] -= mass;
				m_Thick[i] -= down;
				out += mass;
				Touch(x, z);
			}
			else if (r < 1.8f) {
				// (uneven, as what is thrown falls)
				const float share = (1.8f - r) * (0.4f + 1.2f * Fract(std::sin(static_cast<float>(x) * 12.9898f + static_cast<float>(z) * 78.233f) * 43758.547f));
				rim.push_back({ { x, z }, share });
				sum += share;
			}
		}
		// Not all of it falls so near
		const float breaks = broken ? std::clamp(m_Of.Breaks, 0.0f, 1.0f) : 0.0f;
		if (broken) *broken = 0.75f * out * breaks * m_Cell * m_Cell;
		if (sum > 0.0f) for (const auto& [p, share] : rim) if (const float mass = 0.75f * out * (1.0f - breaks) * share / sum; mass > 0.0f) { Add(Index(p.x, p.y), mass); Touch(p.x, p.y); }
		return out * m_Cell * m_Cell;
	}

	void LooseField::Pour(const glm::vec2& at, float radius, float volume) {
		if (Empty() || volume == 0.0f) return;
		radius = std::max(radius, 0.6f * m_Cell);
		const glm::ivec2 from = glm::max(glm::ivec2(glm::floor((at - radius) / m_Cell)), glm::ivec2(0)), to = glm::min(glm::ivec2(glm::ceil((at + radius) / m_Cell)), glm::ivec2(m_Across, m_Along) - 1);
		float sum = 0.0f;
		const auto share = [&](int x, int z) { const float r = glm::length((glm::vec2(x, z) + 0.5f) * m_Cell - at) / radius; return std::max(1.0f - r * r, 0.0f); };
		for (int z = from.y; z <= to.y; z++) for (int x = from.x; x <= to.x; x++) sum += share(x, z);
		if (sum <= 0.0f) return;
		for (int z = from.y; z <= to.y; z++) for (int x = from.x; x <= to.x; x++) {
			const float s = share(x, z);
			if (s <= 0.0f) continue;
			const float mass = volume / (m_Cell * m_Cell) * s / sum;
			const size_t i = Index(x, z);
			if (mass > 0.0f) Add(i, mass);
			else if (m_Mass[i] > 0.0f) { const float left = std::max(m_Mass[i] + mass, 0.0f) / m_Mass[i]; m_Mass[i] *= left; m_Thick[i] *= left; }
			Touch(x, z);
		}
	}

	void LooseField::Block(const Print& print) {
		for (int z = 0; z < print.Size.y; z++) for (int x = 0; x < print.Size.x; x++) {
			const float under = print.Under[static_cast<size_t>(z) * print.Size.x + x];
			if (under == kNothing) continue;
			const size_t i = Index(print.From.x + x, print.From.y + z);
			const float over = print.Over[static_cast<size_t>(z) * print.Size.x + x];
			if (over < m_Bed[i] + m_Thick[i] - 0.02f) continue;   // buried
			if (m_Roof[i] == kNothing) m_Blocked.push_back(static_cast<uint32_t>(i));
			m_Roof[i] = std::min(m_Roof[i], under);
			m_Tall[i] = std::max(m_Tall[i], over);
		}
	}

	void LooseField::ClearBlocked() {
		for (uint32_t i : m_Blocked) { m_Roof[i] = kNothing; m_Tall[i] = -kNothing; }
		m_Blocked.clear();
	}

	// ========================================================================
	// TIME
	// ========================================================================

	bool LooseField::Relax(int tile, bool backwards) {
		const int tx = tile % m_Tiles.x, tz = tile / m_Tiles.x;
		const int x0 = tx * kTile, z0 = tz * kTile, x1 = std::min(x0 + kTile, m_Across), z1 = std::min(z0 + kTile, m_Along);
		const float loose = std::tan(glm::radians(std::clamp(m_Of.Repose, 1.0f, 88.0f))) * m_Cell, packed = std::tan(glm::radians(std::clamp(m_Of.PackedRepose, 1.0f, 88.0f))) * m_Cell;
		const float share = 0.25f * std::clamp(m_Of.Flow, 0.02f, 1.0f);
		static constexpr int kTo[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { -1, 1 } };
		bool moved = false;
		for (int k = 0; k < (z1 - z0) * (x1 - x0); k++) {
			const int n = backwards ? (z1 - z0) * (x1 - x0) - 1 - k : k;
			const int x = x0 + n % (x1 - x0), z = z0 + n / (x1 - x0);
			const size_t a = Index(x, z);
			for (int d = 0; d < 4; d++) {
				const int ox = x + kTo[d][0], oz = z + kTo[d][1];
				if (ox < 0 || ox >= m_Across || oz >= m_Along) continue;
				const size_t b = Index(ox, oz);
				if (m_Thick[a] <= 0.0f && m_Thick[b] <= 0.0f) continue;
				const float diff = m_Bed[a] + m_Thick[a] - m_Bed[b] - m_Thick[b];
				const size_t high = diff > 0.0f ? a : b, low = diff > 0.0f ? b : a;
				if (m_Thick[high] <= 0.0f) continue;
				const float limit = (d < 2 ? 1.0f : 1.41421356f) * glm::mix(loose, packed, PackedOf(high));
				const float over = std::abs(diff) - limit;
				if (over < kSlack * m_Cell) continue;
				float t = std::min(over * share, m_Thick[high]);
				if (m_Roof[low] != kNothing) t = std::min(t, m_Roof[low] - m_Bed[low] - m_Thick[low]);
				if (t < 1e-5f) continue;
				const float mass = m_Mass[high] * t / m_Thick[high];
				m_Mass[high] -= mass;
				m_Thick[high] -= t;
				if (m_Thick[high] < kThin * 0.1f) { m_Mass[low] += m_Mass[high]; m_Mass[high] = m_Thick[high] = 0.0f; }
				m_Mass[low] += mass;
				m_Thick[low] += t;
				m_Stirred[low] = std::min(std::max(m_Stirred[low], 0.7f * m_Stirred[high]) + 0.3f * t / kStirs, 1.0f);
				moved = true;
				Touch(x, z);
				Touch(ox, oz);
			}
		}
		return moved;
	}

	void LooseField::Step(float dt, float falls) {
		if (Empty() || dt <= 0.0f) return;
		if (falls != 0.0f) {
			// Some tiles in each step, with what fell since their last time: a millimetre or so, not to be seen as steps
			const int count = static_cast<int>(m_Awake.size()), round = std::clamp(static_cast<int>(0.001f / (std::abs(falls) * dt)), 1, 240), now = (count + round - 1) / round;
			for (int k = 0; k < now; k++) {
				const int tile = m_NextFall;
				const int x0 = tile % m_Tiles.x * kTile, z0 = tile / m_Tiles.x * kTile;
				const float each = falls * dt * static_cast<float>(count) / static_cast<float>(now);
				for (int z = z0; z < std::min(z0 + kTile, m_Along); z++) for (int x = x0; x < std::min(x0 + kTile, m_Across); x++) {
					const size_t i = Index(x, z);
					if (each > 0.0f) {
						if (m_Roof[i] != kNothing) continue;
						const float some = m_FallShare.size() == m_Mass.size() ? each * m_FallShare[i] : each;
						m_Mass[i] += some;
						m_Thick[i] += some;
						m_Stirred[i] = std::max(m_Stirred[i] - some / 0.03f, 0.0f);
					}
					else if (m_Mass[i] > 0.0f) { const float left = std::max(m_Mass[i] + each, 0.0f) / m_Mass[i]; m_Mass[i] *= left; m_Thick[i] *= left; }
				}
				// (the ones after it draw its last line)
				for (int k2 = 0; k2 < 4; k2++) if (const int ox = tile % m_Tiles.x + (k2 & 1), oz = tile / m_Tiles.x + (k2 >> 1); ox < m_Tiles.x && oz < m_Tiles.y) m_Changed[static_cast<size_t>(oz) * m_Tiles.x + ox] = 1;
				m_Awake[tile] = std::max<uint8_t>(m_Awake[tile], 2);
				m_NextFall = (m_NextFall + 1) % count;
			}
		}
		m_Backwards = !m_Backwards;
		m_AwakeCount = 0;
		const int count = static_cast<int>(m_Awake.size());
		for (int k = 0; k < count; k++) {
			const int tile = m_Backwards ? count - 1 - k : k;
			if (!m_Awake[tile]) continue;
			m_AwakeCount++;
			m_Awake[tile]--;
			Relax(tile, m_Backwards);   // (what moves wakes it up again)
		}
	}

	// ========================================================================
	// THE WIND
	// ========================================================================

	float LooseField::InTheWay(size_t i) const { return std::max(m_Bed[i] + m_Thick[i], m_Tall[i]); }

	float LooseField::Shade(int x, int z, const glm::vec2& way) const {
		// (the air comes down again behind a thing at some 15 degrees)
		constexpr float kDown = 0.27f, kFull = 0.03f;
		static constexpr float kAway[] = { 1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 12.0f, 18.0f, 27.0f, 40.0f };
		const float here = InTheWay(Index(x, z));
		float over = 0.0f;
		for (float d : kAway) {
			const int ox = Near((static_cast<float>(x) - way.x * d)), oz = Near((static_cast<float>(z) - way.y * d));
			if (ox < 0 || oz < 0 || ox >= m_Across || oz >= m_Along) break;
			over = std::max(over, InTheWay(Index(ox, oz)) - d * m_Cell * kDown - here);
		}
		return std::min(over / kFull, 1.0f);
	}

	void LooseField::Blow(float dt, const std::function<glm::vec2(const glm::vec2&)>& windAt, bool round, std::vector<Blown>* blown) {
		if (Empty() || dt <= 0.0f || m_Of.Drifts <= 0.0f || !windAt) return;
		constexpr int kRound = 30;                   // steps in which every tile has its turn, when there are not too many
		constexpr int kMostTiles = 4;                // in a step
		constexpr float kCarries = 1.5e-6f;          // square metres a second for each (m/s)^3 over what it needs: some fifty times what a real wind does
		constexpr float kMostTaken = 0.004f;         // metres of a cell in one turn
		constexpr float kStep = 0.25f;               // metres that it climbs at most in a hop: higher, it stays in front
		const int count = static_cast<int>(m_Awake.size()), now = std::clamp((count + kRound - 1) / kRound, 1, kMostTiles);
		const float turn = dt * static_cast<float>(count) / static_cast<float>(now);
		for (int k = 0; k < now; k++) {
			const int tile = m_NextBlown;
			m_NextBlown = (m_NextBlown + 1) % count;
			const int x0 = tile % m_Tiles.x * kTile, z0 = tile / m_Tiles.x * kTile, x1 = std::min(x0 + kTile, m_Across), z1 = std::min(z0 + kTile, m_Along);
			const glm::vec2 middle = 0.5f * m_Cell * glm::vec2(x0 + x1, z0 + z1), wind = windAt(middle);
			const float speed = glm::length(wind);
			if (!(speed > m_Of.WindFrom)) continue;
			const glm::vec2 way = wind / speed;
			const float hop = std::clamp(0.05f * speed / m_Cell, 2.0f, 16.0f);   // cells
			float taken = 0.0f;
			for (int z = z0; z < z1; z++) for (int x = x0; x < x1; x++) {
				const size_t i = Index(x, z);
				if (m_Thick[i] < 1e-3f || m_Roof[i] != kNothing) continue;
				const float needs = std::max(m_Of.WindFrom, 0.5f) * (1.0f + 1.5f * PackedOf(i));
				if (speed <= needs) continue;
				// Slopes that face it lose more, and what is behind something nothing
				const int bx = std::clamp(Near((static_cast<float>(x) - 2.0f * way.x)), 0, m_Across - 1), bz = std::clamp(Near((static_cast<float>(z) - 2.0f * way.y)), 0, m_Along - 1);
				const float slope = (m_Bed[i] + m_Thick[i] - m_Bed[Index(bx, bz)] - m_Thick[Index(bx, bz)]) / (2.0f * m_Cell);
				const float open = std::clamp(1.0f + 3.0f * slope, 0.0f, 2.5f) * (1.0f - Shade(x, z, way));
				if (open <= 0.0f) continue;
				const float carried = kCarries * m_Of.Drifts * (speed - needs) * (speed + needs) * (speed + needs) * open;
				const float mass = m_Mass[i] * std::min({ carried * turn / (hop * m_Cell), kMostTaken, 0.5f * m_Thick[i] }) / m_Thick[i];
				if (mass < 1e-7f) continue;
				m_Thick[i] -= m_Thick[i] * mass / m_Mass[i];
				m_Mass[i] -= mass;
				taken += mass;
				Touch(x, z, 2);

				// Its hops: over half of it stays where each ends, all of it where the air is still or something is in its way
				m_Gust = m_Gust * 1664525u + 1013904223u;
				const float reach = hop * (0.6f + 0.8f * static_cast<float>(m_Gust >> 16) / 65536.0f);
				glm::vec2 at(x, z);
				size_t last = i;                         // the last place where it could lie
				float left = mass;
				bool outside = false;
				for (int h = 0; h < 4 && left > 0.0f; h++) {
					bool stays = h == 3;
					float height = InTheWay(last);
					for (float gone = 0.0f; gone < reach;) {
						const float d = std::min(2.0f, reach - gone);
						gone += d;
						glm::vec2 p = at + way * d;
						glm::ivec2 c(Near((p.x)), Near((p.y)));
						if (c.x < 0 || c.y < 0 || c.x >= m_Across || c.y >= m_Along) {
							if (!round) { outside = true; break; }
							const glm::vec2 size(m_Across, m_Along);
							p -= glm::floor((p + 0.5f) / size) * size;
							c = glm::clamp(glm::ivec2(Near((p.x)), Near((p.y))), glm::ivec2(0), glm::ivec2(m_Across, m_Along) - 1);
							height = kNothing;           // (it begins again there, as high as it is)
						}
						const size_t to = Index(c.x, c.y);
						if (InTheWay(to) - height > kStep) { stays = true; break; }
						at = p;
						height = InTheWay(to);
						if (m_Bed[to] > m_NoGround && m_Roof[to] == kNothing) last = to;
					}
					if (outside) { left = 0.0f; break; }
					const int lx = static_cast<int>(last % static_cast<size_t>(m_Across)), lz = static_cast<int>(last / static_cast<size_t>(m_Across));
					const float lies = stays ? left : left * std::max(0.6f, Shade(lx, lz, way));
					left -= lies;
					m_Thick[last] += lies * (m_Mass[last] > kThin ? 0.5f + 0.5f * m_Thick[last] / m_Mass[last] : 1.0f);
					m_Mass[last] += lies;
					m_Stirred[last] = std::max(m_Stirred[last] - lies / 0.03f, 0.0f);   // (it leaves it smooth)
					Touch(lx, lz, 2);
				}
			}
			if (blown && taken > 0.0f) blown->push_back({ middle, wind, taken * m_Cell * m_Cell });
		}
	}

	void LooseField::Settle(int steps) {
		WakeAll();
		for (int i = 0; i < steps; i++) { Step(1.0f / 60.0f); if (!m_AwakeCount) break; }
		std::fill(m_Stirred.begin(), m_Stirred.end(), 0.0f);   // (it has been lying there)
	}

}
