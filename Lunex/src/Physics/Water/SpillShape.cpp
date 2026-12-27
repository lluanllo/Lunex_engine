#include "stpch.h"
#include "SpillShape.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kGravity = 9.81f;
		constexpr float kMostRows = 600.0f;
	}

	WaterShape SpillShape::Sheet(const std::vector<glm::vec3>& line, float width, float thickness) {
		std::vector<glm::vec3> over = line;
		float length = 0.0f;
		for (size_t i = 0; i < over.size(); i++) {
			if (i) length += glm::distance(line[i - 1], line[i]);
			over[i].y += Reach(thickness);
		}
		return WaterShape::River(over, std::max(width, 0.02f), std::max({ std::min(width / 8.0f, 0.25f), length / kMostRows, 0.02f }));
	}

	SpillShape SpillShape::Make(const WaterShape& sheet, const std::vector<float>& depths, float width, float thickness, float speed) {
		SpillShape s;
		if (sheet.Empty() || depths.size() != static_cast<size_t>(sheet.CellCount())) return s;
		const int columns = sheet.Across(), count = sheet.Along() + 1;
		const float reach = Reach(thickness), none = reach * 2.0f - 1e-3f;
		thickness = std::max(thickness, 0.002f);
		speed = std::max(speed, 0.05f);
		s.m_Columns = columns;
		s.m_Half = sheet.Size().x * 0.5f;
		s.m_Rows.resize(static_cast<size_t>(count));
		s.m_Ground.assign(static_cast<size_t>(count) * columns, 0.0f);

		// ---- Where there is ground ----
		std::vector<float> held(static_cast<size_t>(count));
		for (int y = 0; y < count; y++) {
			const auto& from = sheet.Rows()[y];
			Row& row = s.m_Rows[y];
			row.Center = from.Center - glm::vec3(0.0f, reach, 0.0f);
			row.Right = from.Right; row.Up = from.Up; row.Forward = from.Forward;
			row.Along = static_cast<float>(y) * sheet.Cell().y;
			const float* line = &depths[static_cast<size_t>(std::min(y, count - 2)) * columns];
			float sum = 0.0f, found = 0.0f;
			for (int x = 0; x < columns; x++) if (line[x] < none) { sum += reach - line[x]; found += 1.0f; }
			// (what hangs over an edge goes along with the rest)
			for (int x = 0; x < columns; x++) s.m_Ground[static_cast<size_t>(y) * columns + x] = line[x] < none ? reach - line[x] : found > 0.0f ? sum / found : 0.0f;
			// (a wall is no floor: water comes off what is steeper than some 70 degrees)
			held[y] = found / static_cast<float>(columns) * glm::smoothstep(0.3f, 0.45f, from.Up.y);
		}
		// It does not leave the ground, nor land, from one line to the next
		const int round = std::max(1, static_cast<int>(std::lround(std::max(thickness, 0.06f) / sheet.Cell().y)));
		for (int y = 0; y < count; y++) {
			float sum = 0.0f, n = 0.0f;
			for (int k = std::max(y - round, 0); k <= std::min(y + round, count - 1); k++) { sum += held[k]; n += 1.0f; }
			s.m_Rows[y].Free = 1.0f - glm::smoothstep(0.25f, 0.75f, sum / n);
		}

		// ---- How it goes down ----
		float v = speed;
		const auto heightOf = [&](int y) { return s.m_Rows[y].Center.y + (1.0f - s.m_Rows[y].Free) * s.GroundAt(y, 0.0f); };
		for (int y = 0; y < count; y++) {
			Row& row = s.m_Rows[y];
			if (y) {
				const Row& before = s.m_Rows[y - 1];
				const float step = row.Along - before.Along, drop = heightOf(y - 1) - heightOf(y);
				const float falls = std::sqrt(std::max(v * v + 2.0f * kGravity * drop, speed * speed * 0.04f));
				// (on the ground, friction holds it to the speed of its slope)
				const float level = speed * (1.0f + 3.0f * std::clamp(drop / step, 0.0f, 1.0f));
				const float slides = level + (v - level) * std::exp(-step / 0.6f);
				v = glm::mix(slides, falls, row.Free);
				row.Time = before.Time + step / v;
				row.Fallen = row.Free > 0.5f ? before.Fallen + step / v : 0.0f;
			}
			row.Speed = v;
			// The same water goes by every line
			const float less = std::clamp(speed / v, 0.02f, 2.0f);
			row.Half = width * 0.5f * std::pow(less, 0.3f);
			row.Thick = thickness * std::pow(less, 0.7f);
		}
		// It ends in the ground, spreading
		const Row last = s.m_Rows.back();
		if (last.Free < 0.5f) {
			const float over = std::min(std::max(width * 1.5f, 0.2f), last.Along * 0.3f);
			for (Row& row : s.m_Rows) {
				const float t = glm::smoothstep(0.0f, 1.0f, (row.Along - (last.Along - over)) / over);
				row.Half *= 1.0f + 0.35f * t;
				row.Thick *= std::sqrt(std::max(1.0f - t, 0.0f));
			}
		}
		return s;
	}

	float SpillShape::GroundAt(int row, float side) const {
		const float* line = &m_Ground[static_cast<size_t>(row) * m_Columns];
		const float x = std::clamp((side * m_Rows[row].Half / m_Half * 0.5f + 0.5f) * static_cast<float>(m_Columns) - 0.5f, 0.0f, static_cast<float>(m_Columns - 1));
		const int i = std::min(static_cast<int>(x), m_Columns - 2);
		return glm::mix(line[i], line[i + 1], x - static_cast<float>(i));
	}

	glm::vec2 SpillShape::Between(int row, float side) const {
		const Row& r = m_Rows[row];
		const float round = std::sqrt(std::max(1.0f - side * side, 0.0f));
		const float ground = GroundAt(row, side), thick = r.Thick * std::pow(round, 0.6f), half = r.Thick * 0.5f * round;
		// (a little into the ground, that no light comes in under it)
		return { glm::mix(ground - 0.01f, -half, r.Free), glm::mix(ground + thick, half, r.Free) };
	}

	void WaterTap::Set(bool open, double now, double forget) {
		while (m_Turns.size() > 1 && m_Turns[1] < now - forget) { m_Turns.erase(m_Turns.begin()); m_First = !m_First; }
		if (open != IsOpen()) m_Turns.push_back(now);
	}

	float WaterTap::At(double when, float ease) const {
		bool open = m_First;
		double since = 1e9, until = 1e9;
		for (double t : m_Turns) {
			if (t > when) { until = t - when; break; }
			open = !open;
			since = when - t;
		}
		if (!open) return 0.0f;
		const float t = static_cast<float>(std::min({ since, until, 1e6 })) / std::max(ease, 1e-4f);
		return t >= 1.0f ? 1.0f : std::sqrt(t * (2.0f - t));
	}

}
