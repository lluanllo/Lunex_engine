#include "stpch.h"
#include "WaterShape.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex {

	namespace {
		// How many cells of about `cell` metres, without going over kMaxCells
		void Divide(const glm::vec2& size, float cell, int& across, int& along) {
			cell = std::max({ cell, 0.02f, std::sqrt(size.x * size.y / static_cast<float>(WaterShape::kMaxCells)) });
			across = std::clamp(static_cast<int>(std::lround(size.x / cell)), 2, 1024);
			along = std::clamp(static_cast<int>(std::lround(size.y / cell)), 2, WaterShape::kMaxCells / across);
		}
	}

	WaterShape WaterShape::Lake(const glm::mat4& place, const glm::vec2& size, float cell) {
		WaterShape s;
		const glm::vec2 metres = glm::max(size, glm::vec2(0.1f));
		Divide(metres, cell, s.m_Across, s.m_Along);
		s.m_Cell = metres / glm::vec2(s.m_Across, s.m_Along);
		// (water is level: only its turn around the vertical counts)
		glm::vec3 right = glm::vec3(place[0]);
		right.y = 0.0f;
		right = glm::length(right) > 1e-4f ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
		Row row;
		row.Right = right;
		row.Up = { 0.0f, 1.0f, 0.0f };
		row.Forward = glm::cross(row.Up, right);
		const glm::vec3 center(place[3]);
		s.m_Rows.reserve(static_cast<size_t>(s.m_Along) + 1);
		for (int y = 0; y <= s.m_Along; y++) {
			row.Center = center + row.Forward * (static_cast<float>(y) * s.m_Cell.y - metres.y * 0.5f);
			s.m_Rows.push_back(row);
		}
		return s;
	}

	WaterShape WaterShape::River(const std::vector<glm::vec3>& line, float width, float cell) {
		WaterShape s;
		s.m_River = true;
		std::vector<glm::vec3> points;
		std::vector<float> distance;
		for (const glm::vec3& p : line) {
			const float step = points.empty() ? 0.0f : glm::distance(points.back(), p);
			if (!points.empty() && !(step > 1e-4f)) continue;
			distance.push_back(points.empty() ? 0.0f : distance.back() + step);
			points.push_back(p);
		}
		if (points.size() < 2) return s;
		const glm::vec2 metres(std::max(width, 0.1f), distance.back());
		Divide(metres, cell, s.m_Across, s.m_Along);
		s.m_Cell = metres / glm::vec2(s.m_Across, s.m_Along);

		s.m_Rows.resize(static_cast<size_t>(s.m_Along) + 1);
		size_t k = 0;
		for (int y = 0; y <= s.m_Along; y++) {
			const float at = std::min(static_cast<float>(y) * s.m_Cell.y, distance.back());
			while (k + 2 < points.size() && distance[k + 1] < at) k++;
			s.m_Rows[y].Center = glm::mix(points[k], points[k + 1], glm::clamp((at - distance[k]) / (distance[k + 1] - distance[k]), 0.0f, 1.0f));
		}
		glm::vec3 level(0.0f, 0.0f, -1.0f);
		for (int pass = 0; pass < 2; pass++)   // (the first one finds which way a river that begins with a fall goes)
			for (int y = pass == 0 ? s.m_Along : 0; pass == 0 ? y >= 0 : y <= s.m_Along; y += pass == 0 ? -1 : 1) {
				const glm::vec3 along = s.m_Rows[std::min(y + 1, s.m_Along)].Center - s.m_Rows[std::max(y - 1, 0)].Center;
				const glm::vec3 flat(along.x, 0.0f, along.z);
				if (glm::length(flat) > glm::length(along) * 0.05f && glm::length(flat) > 1e-5f) level = glm::normalize(flat);
				Row& row = s.m_Rows[y];
				row.Right = glm::cross(level, glm::vec3(0.0f, 1.0f, 0.0f));
				row.Forward = glm::length(along) > 1e-6f ? glm::normalize(along) : level;
				row.Up = glm::normalize(glm::cross(row.Right, row.Forward));
			}
		const float half = metres.x * 0.5f;
		for (int y = 0; y < s.m_Along; y++) {
			const Row& a = s.m_Rows[y];
			const Row& b = s.m_Rows[y + 1];
			s.m_Rises += std::max(b.Center.y - a.Center.y, 0.0f);
			for (float side : { -half, half })
				s.m_Folds |= glm::dot(b.Center + b.Right * side - a.Center - a.Right * side, a.Forward) < 0.0f;
		}
		s.MakeBins();
		return s;
	}

	void WaterShape::MakeBins() {
		glm::vec3 lo, hi;
		Bounds(lo, hi);
		m_BinSize = std::max({ Size().x * 0.5f, m_Cell.y * 2.0f, 0.25f });
		m_BinFrom = glm::vec2(lo.x, lo.z) - m_BinSize * 0.5f;
		const glm::vec2 span = glm::vec2(hi.x, hi.z) - m_BinFrom + m_BinSize * 0.5f;
		while (span.x / m_BinSize * (span.y / m_BinSize) > 65536.0f) m_BinSize *= 2.0f;
		m_Bins = glm::max(glm::ivec2(glm::ceil(span / m_BinSize)), glm::ivec2(1));
		// Each row, in every bin that its line may cross
		const float half = Size().x * 0.5f + m_Cell.y;
		std::vector<std::pair<uint32_t, uint32_t>> all;
		for (uint32_t r = 0; r < m_Rows.size(); r++) {
			const Row& row = m_Rows[r];
			const glm::vec2 c(row.Center.x, row.Center.z), reach = glm::abs(glm::vec2(row.Right.x, row.Right.z)) * half + m_Cell.y;
			const glm::ivec2 a = glm::clamp(glm::ivec2((c - reach - m_BinFrom) / m_BinSize), glm::ivec2(0), m_Bins - 1);
			const glm::ivec2 b = glm::clamp(glm::ivec2((c + reach - m_BinFrom) / m_BinSize), glm::ivec2(0), m_Bins - 1);
			for (int z = a.y; z <= b.y; z++)
				for (int x = a.x; x <= b.x; x++) all.emplace_back(static_cast<uint32_t>(z * m_Bins.x + x), r);
		}
		std::sort(all.begin(), all.end());
		m_BinStart.assign(static_cast<size_t>(m_Bins.x) * m_Bins.y + 1, 0);
		m_BinRows.resize(all.size());
		for (size_t i = 0; i < all.size(); i++) { m_BinStart[all[i].first + 1]++; m_BinRows[i] = all[i].second; }
		for (size_t i = 1; i < m_BinStart.size(); i++) m_BinStart[i] += m_BinStart[i - 1];
	}

	WaterShape::Row WaterShape::RowAt(float along) const {
		const float y = glm::clamp(along / m_Cell.y, 0.0f, static_cast<float>(m_Along));
		const int i = std::min(static_cast<int>(y), m_Along - 1);
		const float t = y - static_cast<float>(i);
		const Row& a = m_Rows[i];
		const Row& b = m_Rows[i + 1];
		return { glm::mix(a.Center, b.Center, t), glm::normalize(glm::mix(a.Right, b.Right, t)), glm::normalize(glm::mix(a.Up, b.Up, t)), glm::normalize(glm::mix(a.Forward, b.Forward, t)) };
	}

	glm::vec3 WaterShape::PointAt(const glm::vec2& at) const {
		const Row row = RowAt(at.y);
		return row.Center + row.Right * (at.x - Size().x * 0.5f);
	}

	bool WaterShape::Find(const glm::vec3& point, glm::vec2& at) const {
		if (Empty()) return false;
		const glm::vec2 size = Size();
		if (!m_River) {
			const glm::vec3 d = point - m_Rows.front().Center;
			at = { glm::dot(d, m_Rows.front().Right) + size.x * 0.5f, glm::dot(d, m_Rows.front().Forward) };
			return at.x >= 0.0f && at.y >= 0.0f && at.x <= size.x && at.y <= size.y;
		}
		const glm::vec2 bin = (glm::vec2(point.x, point.z) - m_BinFrom) / m_BinSize;
		if (!(bin.x >= 0.0f && bin.y >= 0.0f && bin.x < static_cast<float>(m_Bins.x) && bin.y < static_cast<float>(m_Bins.y))) return false;
		const size_t b = static_cast<size_t>(static_cast<int>(bin.y)) * m_Bins.x + static_cast<int>(bin.x);
		float best = std::numeric_limits<float>::max();
		for (uint32_t i = m_BinStart[b]; i < m_BinStart[b + 1]; i++) {
			const uint32_t r = m_BinRows[i];
			if (r + 1 >= m_Rows.size()) continue;
			const Row& row = m_Rows[r];
			const Row& next = m_Rows[r + 1];
			// Between the lines of both rows
			const float from = glm::dot(point - row.Center, row.Forward), to = glm::dot(point - next.Center, next.Forward);
			if (from < 0.0f || to > 0.0f) continue;
			const float t = from / std::max(from - to, 1e-6f);
			const glm::vec3 d = point - glm::mix(row.Center, next.Center, t);
			const float across = glm::dot(d, glm::normalize(glm::mix(row.Right, next.Right, t)));
			if (std::abs(across) > size.x * 0.5f || glm::dot(d, d) >= best) continue;
			best = glm::dot(d, d);
			at = { across + size.x * 0.5f, (static_cast<float>(r) + t) * m_Cell.y };
		}
		return best < std::numeric_limits<float>::max();
	}

	void WaterShape::Bounds(glm::vec3& min, glm::vec3& max) const {
		min = glm::vec3(std::numeric_limits<float>::max());
		max = -min;
		const float half = Size().x * 0.5f;
		for (const Row& row : m_Rows)
			for (float side : { -half, half }) {
				const glm::vec3 p = row.Center + row.Right * side;
				min = glm::min(min, p);
				max = glm::max(max, p);
			}
	}

	float WaterShape::Slope(int row) const {
		const Row& r = m_Rows[std::clamp(row, 0, m_Along)];
		return std::max(-r.Forward.y, 0.0f) / std::max(std::sqrt(std::max(1.0f - r.Forward.y * r.Forward.y, 0.0f)), 0.05f);
	}

	std::vector<float> WaterShape::Depths(const std::vector<glm::vec3>& corners, float depth) const {
		const int count = CellCount();
		std::vector<float> out(static_cast<size_t>(count), depth);
		if (Empty() || corners.size() < 3) return out;
		std::vector<glm::vec3> centers(static_cast<size_t>(count));
		for (int y = 0; y < m_Along; y++)
			for (int x = 0; x < m_Across; x++) centers[static_cast<size_t>(y) * m_Across + x] = CellCenter(x, y);

		// The cells, by where they are seen from above
		glm::vec3 lo, hi;
		Bounds(lo, hi);
		float side = std::max(std::max(m_Cell.x, m_Cell.y), 0.05f);
		const glm::vec2 from(lo.x, lo.z), span = glm::vec2(hi.x, hi.z) - from;
		while (span.x / side * (span.y / side) > 1000000.0f) side *= 2.0f;
		const glm::ivec2 bins = glm::ivec2(span / side) + 1;
		const auto binOf = [&](float x, float z) { return glm::clamp(glm::ivec2((glm::vec2(x, z) - from) / side), glm::ivec2(0), bins - 1); };
		std::vector<uint32_t> start(static_cast<size_t>(bins.x) * bins.y + 1, 0), cells(static_cast<size_t>(count));
		for (const glm::vec3& c : centers) { const glm::ivec2 b = binOf(c.x, c.z); start[static_cast<size_t>(b.y) * bins.x + b.x + 1]++; }
		for (size_t i = 1; i < start.size(); i++) start[i] += start[i - 1];
		std::vector<uint32_t> next(start.begin(), start.end() - 1);
		for (int i = 0; i < count; i++) { const glm::ivec2 b = binOf(centers[i].x, centers[i].z); cells[next[static_cast<size_t>(b.y) * bins.x + b.x]++] = static_cast<uint32_t>(i); }

		// Straight up and down from each cell: the nearest ground below, and whether what is nearest above is seen from
		// below (a bridge) or from above (the cell is inside the ground)
		constexpr float kFar = std::numeric_limits<float>::max();
		std::vector<float> below(static_cast<size_t>(count), -kFar), above(static_cast<size_t>(count), kFar);
		std::vector<uint8_t> inside(static_cast<size_t>(count), 0);
		for (size_t t = 0; t + 2 < corners.size(); t += 3) {
			const glm::vec3& a = corners[t];
			const glm::vec3& b = corners[t + 1];
			const glm::vec3& c = corners[t + 2];
			const glm::vec3 min = glm::min(a, glm::min(b, c)), max = glm::max(a, glm::max(b, c));
			if (max.x < lo.x || max.z < lo.z || min.x > hi.x || min.z > hi.z || max.y < lo.y - depth) continue;
			// (twice the area seen from above: positive when it faces up)
			const float area = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z);
			if (std::abs(area) < 1e-10f) continue;
			const glm::ivec2 p = binOf(min.x, min.z), q = binOf(max.x, max.z);
			for (int z = p.y; z <= q.y; z++)
				for (int x = p.x; x <= q.x; x++) {
					const size_t bin = static_cast<size_t>(z) * bins.x + x;
					for (uint32_t i = start[bin]; i < start[bin + 1]; i++) {
						const uint32_t cell = cells[i];
						const glm::vec3& at = centers[cell];
						const float v = ((at.z - a.z) * (c.x - a.x) - (at.x - a.x) * (c.z - a.z)) / area;
						const float w = ((b.z - a.z) * (at.x - a.x) - (b.x - a.x) * (at.z - a.z)) / area;
						if (v < -1e-5f || w < -1e-5f || v + w > 1.00001f) continue;
						const float y = a.y + (b.y - a.y) * v + (c.y - a.y) * w;
						if (y <= at.y) below[cell] = std::max(below[cell], y);
						else if (y < above[cell]) { above[cell] = y; inside[cell] = area > 0.0f; }
					}
				}
		}
		for (int i = 0; i < count; i++)
			out[i] = inside[i] ? 0.0f : std::min(depth, centers[i].y - below[i]);
		return out;
	}

	std::vector<float> WaterShape::OnlyBasins(std::vector<float> depths, float dry) const {
		std::vector<int> open;
		const auto drain = [&](int x, int y) {
			if (x < 0 || y < 0 || x >= m_Across || y >= m_Along) return;
			const int i = y * m_Across + x;
			if (depths[i] > dry) open.push_back(i);
			depths[i] = 0.0f;
		};
		for (int x = 0; x < m_Across; x++) { drain(x, 0); drain(x, m_Along - 1); }
		for (int y = 0; y < m_Along; y++) { drain(0, y); drain(m_Across - 1, y); }
		while (!open.empty()) {
			const int i = open.back(), x = i % m_Across, y = i / m_Across;
			open.pop_back();
			drain(x - 1, y); drain(x + 1, y); drain(x, y - 1); drain(x, y + 1);
		}
		return depths;
	}

}
