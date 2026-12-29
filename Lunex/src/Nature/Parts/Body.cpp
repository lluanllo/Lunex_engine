#include "stpch.h"
#include "Pieces.h"

#include <algorithm>
#include <cmath>

// Mushroom caps, fruits, bulbs, pods, cups, cactuses (an outline turned around an axis), and plates of bark

namespace Lunex::Nature {

	namespace {
		struct Turned2D { std::vector<glm::vec2> Line; bool Ribbed = true; };   // radius and height, from the base to the end

		void Revolve(Surface& s, const Part& part, const Site& site, const Turned2D& of, const glm::vec3& base, float radius, float height, int sides, uint32_t seed) {
			const glm::vec3 y = site.Direction, x = Unit(site.Face, Across(y)), z = glm::cross(y, x);
			const int ribs = part.Int(P::Ribs), columns = sides + 1, count = static_cast<int>(of.Line.size());
			const float random = Chance(site.Key, 4001), lumps = part.Get(P::Lumps);
			std::vector<glm::vec3> points(count * sides);
			for (int i = 0; i < count; i++) for (int a = 0; a < sides; a++) {
				const float around = kTau * a / sides;
				float r = of.Line[i].x;
				if (ribs > 0 && of.Ribbed) r *= 1.0f - part.Get(P::RibDepth) * (1.0f - std::pow(std::abs(std::sin(around * ribs * 0.5f)), 0.7f));
				glm::vec3 p = (x * std::cos(around) + z * std::sin(around)) * r + y * of.Line[i].y;
				if (lumps > 0.0f) p *= 1.0f + lumps * 0.5f * Fractal(p / (radius * part.Get(P::LumpSize)), 3, seed);
				points[i * sides + a] = base + p;
			}
			const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
			float along = 0.0f;
			for (int i = 0; i < count; i++) {
				if (i > 0) along += glm::length(of.Line[i] - of.Line[i - 1]);
				for (int a = 0; a < columns; a++) {
					const int here = a % sides;
					const glm::vec3 round = points[i * sides + (here + 1) % sides] - points[i * sides + (here + sides - 1) % sides];
					const glm::vec3 up = points[std::min(i + 1, count - 1) * sides + here] - points[std::max(i - 1, 0) * sides + here];
					const glm::vec3 p = points[i * sides + here];
					// (at a pole there is no way round)
					const glm::vec3 n = of.Line[i].x < radius * 0.004f ? y * (i == 0 ? -1.0f : 1.0f) : Unit(glm::cross(round, up), Unit(p - base));
					AddVertex(s, p, n, { static_cast<float>(a) / sides, along / std::max(radius, 1e-5f) }, { random, glm::clamp(of.Line[i].y / std::max(height, 1e-6f), 0.0f, 1.0f) }, { site.Sway, site.Moment, 0.0f, 1.0f });
				}
			}
			for (int i = 0; i + 1 < count; i++) for (int a = 0; a < sides; a++) {
				const uint32_t p = first + i * columns + a, q = p + columns;
				if (of.Line[i].x > 1e-7f) s.Indices.insert(s.Indices.end(), { p, p + 1, q });
				if (of.Line[i + 1].x > 1e-7f) s.Indices.insert(s.Indices.end(), { p + 1, q + 1, q });
			}
		}
	}

	namespace {
		// The mushrooms of a dead trunk: half a plate, level with the ground whatever it holds on to
		void MakeShelf(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
			const float height = part.Get(P::Length) * site.Scale, radius = part.Get(P::Width) * 0.5f * site.Scale;
			const glm::vec3 up(0, 1, 0), wall = part.On ? site.Normal : site.Direction;
			if (part.On && wall.y > 0.8f) return;   // (over it there is no side to come out of)
			const glm::vec3 out = Unit(glm::vec3(wall.x, 0, wall.z), Unit(glm::vec3(site.Face.x, 0, site.Face.z), glm::vec3(1, 0, 0))), side = glm::cross(up, out);
			const float detail = std::sqrt(part.Get(P::Detail) * w.Of.Detail) * (0.6f + 1.4f * std::sqrt(std::min(radius * w.Of.Size * 4.0f, 1.0f)));
			const int rows = std::clamp(static_cast<int>(9 * detail), 4, 28), columns = std::clamp(static_cast<int>(16 * detail), 7, 56);
			const uint32_t seed = static_cast<uint32_t>(site.Key >> 9);
			const float random = Chance(site.Key, 4001), lumps = part.Get(P::Lumps), droop = 0.12f + 0.18f * Chance(site.Key, 4003), deep = radius * (0.35f + 0.6f * part.Get(P::Sink));
			// `over` 1: its skin; 0: where it breathes
			const auto point = [&](int i, int a, bool over) {
				const float u = static_cast<float>(i) / rows, x = -1.0f + 2.0f * a / columns, around = x * kPi * 0.56f;
				const float wave = Noise(glm::vec3(x * 2.3f, 1.7f, 0.0f), seed) * 0.2f + Noise(glm::vec3(x * 7.0f, 5.1f, 0.0f), seed) * 0.06f;
				const float reach = radius * u * (1.0f + wave) * (1.0f + lumps * 0.5f * Noise(glm::vec3(x * 4.0f, 9.0f, 0.0f), seed));
				// Each year it grew a ring, a step under the last
				const float rings = 0.1f * std::sin(u * 17.0f + 3.0f * wave * 5.0f + random * 6.0f) * u;
				const float top = height * (1.0f - 0.85f * u * u + rings), under = -height * 1.1f * std::pow(1.0f - u, 1.4f);
				const float fall = -radius * droop * u * u + radius * 0.3f * u * Noise(glm::vec3(x * 1.6f, 2.9f, u), seed + 3u);
				const float rim = std::sqrt(std::max(0.0f, 1.0f - std::pow(u, 10.0f)));   // (it closes round)
				return site.Position - out * deep + out * (std::cos(around) * reach * 1.25f + deep * u * 0.2f) + side * (std::sin(around) * reach) + up * (fall + glm::mix(0.075f * height, over ? top : under, rim));
			};
			Piece piece;
			piece.Of = &part;
			piece.Key = site.Key;
			piece.Length = height;
			piece.Sway = site.Sway;
			piece.Moment = site.Moment;
			piece.Scale = site.Scale;
			for (const bool over : { true, false }) {
				const size_t index = w.SurfaceOf(part, over ? Skin::Outside : Skin::Inside);
				Surface& s = w.Out.Surfaces[index];
				const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
				if (over) { piece.Surface = index; piece.FirstIndex = s.Indices.size(); }
				for (int i = 0; i <= rows; i++) for (int a = 0; a <= columns; a++) {
					const glm::vec3 p = point(i, a, over), round = point(std::max(i, 1), std::min(a + 1, columns), over) - point(std::max(i, 1), std::max(a - 1, 0), over), along = point(std::min(i + 1, rows), a, over) - point(std::max(i - 1, 0), a, over);
					const glm::vec3 n = Unit(glm::cross(along, round) * (over ? 1.0f : -1.0f), over ? up : -up);
					const float u = static_cast<float>(i) / rows;
					AddVertex(s, p, n, { static_cast<float>(a) / columns, u }, { random, u }, { site.Sway, site.Moment, 0.0f, glm::mix(0.55f, 1.0f, u) });
				}
				for (int i = 0; i < rows; i++) for (int a = 0; a < columns; a++) {
					const uint32_t p = first + i * (columns + 1) + a, q = p + columns + 1;
					if (over) s.Indices.insert(s.Indices.end(), { p, q, p + 1, p + 1, q, q + 1 });
					else s.Indices.insert(s.Indices.end(), { p, p + 1, q, p + 1, q + 1, q });
				}
				if (over) piece.IndexCount = s.Indices.size() - piece.FirstIndex;
			}
			piece.Line = { { site.Position, out, side, radius, 0.0f, 0.0f }, { site.Position + out * radius, out, side, radius * 0.5f, radius, 1.0f } };
			pieces.push_back(std::move(piece));
		}
	}

	void MakeBody(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		const float height = part.Get(P::Length) * site.Scale, radius = part.Get(P::Width) * 0.5f * site.Scale;
		if (height < 1e-5f || radius < 1e-5f) return;
		if (part.As<BodyForm>(P::Form) == BodyForm::Shelf) { MakeShelf(w, part, site, pieces); return; }
		const float detail = part.Get(P::Detail) * w.Of.Detail, size = std::max(radius, height * 0.5f) * w.Of.Size;
		const int rows = std::clamp(static_cast<int>((5.0f + 14.0f * std::sqrt(size)) * std::sqrt(detail)), 4, 64);
		const int ribs = part.Int(P::Ribs);
		const int sides = std::clamp(std::max(static_cast<int>((6.0f + 26.0f * std::sqrt(size)) * std::sqrt(detail)), ribs * 5), 5, 220);
		const uint32_t seed = static_cast<uint32_t>(site.Key >> 9);
		const BodyForm form = part.As<BodyForm>(P::Form);
		const glm::vec3 base = site.Position - site.Direction * (height * part.Get(P::Sink));

		Piece piece;
		piece.Of = &part;
		piece.Key = site.Key;
		piece.Length = height;
		piece.Sway = site.Sway;
		piece.Moment = site.Moment;
		piece.Scale = site.Scale;

		std::vector<glm::vec2> outside, inside;
		if (form == BodyForm::Cap) {
			// Under it from the stalk to its edge, that turns down a little; over it, the dome the curve draws
			const float hang = 0.28f * height;
			for (int i = 0; i <= rows / 2; i++) { const float t = static_cast<float>(i) / (rows / 2); inside.push_back({ radius * glm::mix(0.04f, 0.97f, t), glm::mix(0.05f * height, -hang, t * t) }); }
			for (int i = 0; i <= rows; i++) { const float a = i * kPi * 0.5f / rows; outside.push_back({ radius * std::cos(a) * part.Profile.At(static_cast<float>(i) / rows), -hang + (height + hang) * std::sin(a) }); }
		}
		else if (form == BodyForm::Cup) {
			const float wall = radius * glm::mix(0.02f, 0.4f, part.Get(P::Thick));
			for (int i = 0; i <= rows; i++) { const float t = static_cast<float>(i) / rows; outside.push_back({ radius * part.Profile.At(t) * std::sqrt(std::min(1.0f, t * 4.0f)), height * t }); }
			for (int i = rows; i >= 0; i--) { const glm::vec2 o = outside[i]; inside.push_back({ std::max(0.0f, o.x - (i == rows ? 0.0f : wall)), i == 0 ? wall : std::max(o.y, wall) }); }
		}
		else for (int i = 0; i <= rows; i++) {
			const float t = static_cast<float>(i) / rows, ball = 0.5f - 0.5f * std::cos(kPi * t);
			if (form == BodyForm::Ball) outside.push_back({ radius * std::sin(kPi * t), height * ball });
			else outside.push_back({ radius * part.Profile.At(ball) * std::sqrt(std::max(0.0f, 1.0f - std::pow(2.0f * ball - 1.0f, 8.0f))), height * ball });
		}

		const size_t index = w.SurfaceOf(part, Skin::Outside);
		piece.Surface = index;
		piece.FirstIndex = w.Out.Surfaces[index].Indices.size();
		Revolve(w.Out.Surfaces[index], part, site, { outside, form != BodyForm::Cap }, base, radius, height, sides, seed);
		piece.IndexCount = w.Out.Surfaces[index].Indices.size() - piece.FirstIndex;
		// (the ribs of a cap are its gills)
		if (!inside.empty()) {
			const size_t deep = w.SurfaceOf(part, Skin::Inside), from = w.Out.Surfaces[deep].Indices.size();
			Revolve(w.Out.Surfaces[deep], part, site, { inside, true }, base, radius, height, sides, seed);
			if (form == BodyForm::Cup) {   // what grows on a cup grows in it: the points of a geode
				piece.Surface = deep;
				piece.FirstIndex = from;
				piece.IndexCount = w.Out.Surfaces[deep].Indices.size() - from;
			}
		}

		const glm::vec3 side = Unit(site.Face, Across(site.Direction));
		for (const glm::vec2& p : outside) {
			if (!piece.Line.empty() && p.y <= piece.Line.back().Distance) continue;
			const float y = std::max(p.y, 0.0f);
			piece.Line.push_back({ base + site.Direction * p.y, site.Direction, side, p.x, y, y / height });
		}
		if (piece.Line.size() > 1) pieces.push_back(std::move(piece));
	}

	void MakePlate(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		const float length = part.Get(P::Length) * site.Scale, width = part.Get(P::Width) * site.Scale;
		if (length < 1e-4f || width < 1e-4f) return;
		const float round = site.HostRadius > 0.0f ? site.HostRadius : part.Get(P::Radius) * site.Scale, half = std::min(width * 0.5f / round, kPi * 0.9f);
		const float thick = part.Get(P::Thick) * width * 0.18f, ragged = part.Get(P::Ragged);
		const float detail = std::sqrt(part.Get(P::Detail) * w.Of.Detail);
		const int rows = std::clamp(static_cast<int>((6 + std::abs(part.Get(P::Curl)) / 25.0f) * detail), 3, 40), columns = std::clamp(static_cast<int>((4 + half * 5.0f) * detail), 3, 40);
		const uint32_t seed = static_cast<uint32_t>(site.Key >> 9);
		const glm::vec3 n = site.Face, along = Unit(site.Direction - n * glm::dot(n, site.Direction), Across(n)), side = glm::cross(along, n);
		glm::vec3 from = site.Position;
		if (part.On == 0) from += n * (round * (1.0f - std::cos(half)) + thick - 0.3f * part.Get(P::Sink) * width);

		// Along itself it leaves the surface: from the end that holds to the loose one
		std::vector<glm::vec2> line{ { 0.0f, 0.0f } };
		std::vector<float> turned{ 0.0f };
		float angle = 0.0f;
		for (int i = 0; i < rows; i++) {
			const float t = (i + 0.5f) / rows;
			angle = glm::radians(part.Get(P::Lift)) * Smooth(0.0f, 0.6f, t) + glm::radians(part.Get(P::Curl)) * t * t * t;
			line.push_back(line.back() + glm::vec2(std::cos(angle), std::sin(angle)) * (length / rows));
			turned.push_back(angle);
		}
		const float random = Chance(site.Key, 5001);
		const auto point = [&](int i, int c, float deep) {
			const float t = static_cast<float>(i) / rows, x = -1.0f + 2.0f * c / columns;
			const float torn = 1.0f - ragged * (0.28f + 0.28f * Noise(glm::vec3(t * 5.0f, x > 0 ? 4.0f : 9.0f, 0.5f), seed)) - 0.25f * ragged * Smooth(0.75f, 1.0f, std::abs(2 * t - 1));
			const float a = half * x * torn;
			const float ends = ragged * length * 0.12f * Noise(glm::vec3(x * 2.5f, t > 0.5f ? 2.0f : 7.0f, 1.5f), seed + 3u) * std::abs(2 * t - 1);
			const glm::vec3 away = Unit(n * std::cos(a) + side * std::sin(a));
			const glm::vec3 lifted = along * line[i].x + away * line[i].y, thin = away * std::cos(turned[i]) - along * std::sin(turned[i]);
			return from - n * round + away * (round + 0.002f * width) + lifted - along * (length * 0.5f - ends) + thin * (thick * (1.0f - deep) + thick * 0.25f * Noise(glm::vec3(x * 3.0f, t * 6.0f, 2.2f), seed + 5u));
		};
		const size_t outside = w.SurfaceOf(part, Skin::Outside), inside = w.SurfaceOf(part, Skin::Inside);
		Piece piece;
		piece.Of = &part;
		piece.Key = site.Key;
		piece.Length = length;
		piece.Sway = site.Sway;
		piece.Moment = site.Moment;
		piece.Scale = site.Scale;
		piece.Surface = outside;
		piece.FirstIndex = w.Out.Surfaces[outside].Indices.size();
		const glm::vec4 color(site.Sway, site.Moment, 0.0f, 1.0f);
		for (int sheet = 0; sheet < 2; sheet++) {
			Surface& s = w.Out.Surfaces[sheet ? inside : outside];
			const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
			for (int i = 0; i <= rows; i++) for (int c = 0; c <= columns; c++) {
				const float deep = static_cast<float>(sheet);
				const glm::vec3 up = point(std::min(i + 1, rows), c, deep) - point(std::max(i - 1, 0), c, deep), out = point(i, std::min(c + 1, columns), deep) - point(i, std::max(c - 1, 0), deep);
				const glm::vec3 normal = Unit(glm::cross(out, up), n) * (sheet ? -1.0f : 1.0f);
				AddVertex(s, point(i, c, deep), normal, { (static_cast<float>(c) / columns - 0.5f) * half / kPi, length * i / rows }, { random, round }, color);
			}
			for (int i = 0; i < rows; i++) for (int c = 0; c < columns; c++) {
				const uint32_t p = first + i * (columns + 1) + c, q = p + columns + 1;
				if (sheet) s.Indices.insert(s.Indices.end(), { p, q, p + 1, p + 1, q, q + 1 });
				else s.Indices.insert(s.Indices.end(), { p, p + 1, q, p + 1, q + 1, q });
			}
		}
		piece.IndexCount = w.Out.Surfaces[outside].Indices.size() - piece.FirstIndex;
		// Its thickness, seen from the side
		Surface& s = w.Out.Surfaces[inside];
		const auto wall = [&](int i0, int c0, int i1, int c1) {
			const glm::vec3 a = point(i0, c0, 0), b = point(i1, c1, 0), c = point(i0, c0, 1), d = point(i1, c1, 1);
			const glm::vec3 normal = Unit(glm::cross(c - a, b - a));
			const uint32_t v = AddVertex(s, a, normal, { 0, 0 }, { random, round }, color);
			AddVertex(s, b, normal, { 0.1f, 0 }, { random, round }, color); AddVertex(s, c, normal, { 0, thick }, { random, round }, color); AddVertex(s, d, normal, { 0.1f, thick }, { random, round }, color);
			s.Indices.insert(s.Indices.end(), { v, v + 2, v + 1, v + 1, v + 2, v + 3 });
		};
		for (int c = 0; c < columns; c++) { wall(0, c, 0, c + 1); wall(rows, c + 1, rows, c); }
		for (int i = 0; i < rows; i++) { wall(i + 1, 0, i, 0); wall(i, columns, i + 1, columns); }
		for (int i = 0; i <= rows; i++) piece.Line.push_back({ point(i, columns / 2, 0.0f), along, side, width * 0.1f, length * i / rows, static_cast<float>(i) / rows });
		pieces.push_back(std::move(piece));
	}

}
