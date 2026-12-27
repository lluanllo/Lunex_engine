#include "stpch.h"
#include "Pieces.h"

#include <algorithm>
#include <cmath>

// Crystals: what is left inside of a set of planes, as they really grow. Each habit is a set of planes

namespace Lunex::Nature {

	namespace {
		struct Plane { glm::vec3 Normal; float Distance; };

		// The face a plane leaves: a large square cut by the rest
		std::vector<glm::vec3> Face(const std::vector<Plane>& planes, size_t of, float large) {
			const glm::vec3 n = planes[of].Normal, a = Across(n), b = glm::cross(n, a), middle = n * planes[of].Distance;
			std::vector<glm::vec3> face{ middle - a * large - b * large, middle + a * large - b * large, middle + a * large + b * large, middle - a * large + b * large };
			for (size_t k = 0; k < planes.size() && !face.empty(); k++) {
				if (k == of) continue;
				std::vector<glm::vec3> cut;
				for (size_t i = 0; i < face.size(); i++) {
					const glm::vec3 &p = face[i], &q = face[(i + 1) % face.size()];
					const float dp = glm::dot(p, planes[k].Normal) - planes[k].Distance, dq = glm::dot(q, planes[k].Normal) - planes[k].Distance;
					if (dp <= 0.0f) cut.push_back(p);
					if ((dp < 0.0f && dq > 0.0f) || (dp > 0.0f && dq < 0.0f)) cut.push_back(p + (q - p) * (dp / (dp - dq)));
				}
				face = std::move(cut);
			}
			// (corners where several planes meet come out more than once)
			std::vector<glm::vec3> clean;
			for (const glm::vec3& p : face) if (clean.empty() || (glm::length(p - clean.back()) > large * 1e-5f && glm::length(p - clean.front()) > large * 1e-5f)) clean.push_back(p);
			if (clean.size() < 3) clean.clear();
			return clean;
		}
	}

	void MakeCrystal(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		const float length = part.Get(P::Length) * site.Scale, radius = part.Get(P::Radius) * site.Scale;
		if (length < 1e-5f || radius < 1e-5f) return;
		const float uneven = part.Get(P::Uneven), tip = std::max(part.Get(P::TipLength) * length, radius * 0.05f);
		const int sides = std::max(3, part.Int(P::Sides));
		const Habit habit = part.As<Habit>(P::Habit);
		const auto by = [&](int k, float much) { return 1.0f + Either(site.Key, 6000 + k) * much * uneven; };

		std::vector<Plane> planes;
		// Its sides, and a point made of as many faces, each one at its own height: large and small ones in turn
		const auto point = [&](float sign, float at) {
			for (int k = 0; k < sides; k++) {
				const float a = kTau * k / sides;
				const glm::vec3 n = glm::normalize(glm::vec3(std::cos(a) * tip, sign * radius, std::sin(a) * tip));
				const float high = at - tip * uneven * ((k & 1) ? 0.0f : 0.45f) - tip * uneven * 0.4f * Chance(site.Key, 6100 + k + (sign > 0 ? 0 : 50));
				planes.push_back({ n, glm::dot(n, glm::vec3(0, sign * high, 0)) });
			}
		};
		switch (habit) {
			case Habit::Quartz: case Habit::Double:
				for (int k = 0; k < sides; k++) planes.push_back({ { std::cos(kTau * k / sides), 0.0f, std::sin(kTau * k / sides) }, radius * by(k, 0.3f) });
				point(1.0f, length);
				if (habit == Habit::Double) point(-1.0f, 0.0f);
				else planes.push_back({ { 0, -1, 0 }, 0.0f });
				break;
			case Habit::Blade: {
				planes = { { { 0, 0, 1 }, radius * 0.22f }, { { 0, 0, -1 }, radius * 0.22f * by(1, 0.4f) }, { { 1, 0, 0 }, radius }, { { -1, 0, 0 }, radius * by(2, 0.3f) }, { { 0, -1, 0 }, 0.0f } };
				for (float side : { -1.0f, 1.0f }) {
					planes.push_back({ glm::normalize(glm::vec3(side, 0, 1.6f)), radius * 0.62f });
					planes.push_back({ glm::normalize(glm::vec3(side, 0, -1.6f)), radius * 0.62f });
					const glm::vec3 n = glm::normalize(glm::vec3(side * tip, radius * by(side > 0 ? 3 : 4, 1.0f), 0));
					planes.push_back({ n, n.y * length });
				}
				break;
			}
			case Habit::Cube:
				planes = { { { 1, 0, 0 }, radius * by(0, 0.3f) }, { { -1, 0, 0 }, radius * by(1, 0.3f) }, { { 0, 0, 1 }, radius * by(2, 0.3f) }, { { 0, 0, -1 }, radius * by(3, 0.3f) }, { { 0, 1, 0 }, length * by(4, 0.15f) }, { { 0, -1, 0 }, 0.0f } };
				break;
			case Habit::Octahedron:
				for (int k = 0; k < 8; k++) {
					const glm::vec3 n = glm::normalize(glm::vec3((k & 1 ? 1 : -1) * length * 0.5f, (k & 2 ? 1 : -1) * radius, (k & 4 ? 1 : -1) * length * 0.5f));
					planes.push_back({ n, glm::dot(n, glm::vec3(0, length * 0.5f, 0)) + std::abs(n.y) * length * 0.5f * by(k, 0.25f) });
				}
				break;
			case Habit::Shard: {
				// Broken: no two sides alike, and it gets thin
				const int count = std::max(4, sides);
				for (int k = 0; k < count; k++) {
					const float a = kTau * (k + 0.7f * uneven * Either(site.Key, 6200 + k)) / count, lean = radius / length * (0.55f + 0.6f * Chance(site.Key, 6230 + k));
					const glm::vec3 n = glm::normalize(glm::vec3(std::cos(a), lean, std::sin(a)));
					planes.push_back({ n, n.x * std::cos(a) * radius * by(k, 0.4f) + n.z * std::sin(a) * radius * by(k, 0.4f) });
				}
				const glm::vec3 n = glm::normalize(glm::vec3(Either(site.Key, 6260), 0.55f, Either(site.Key, 6261)));
				planes.push_back({ n, n.y * length * 0.93f });
				planes.push_back({ { 0, 1, 0 }, length });
				planes.push_back({ { 0, -1, 0 }, 0.0f });
				break;
			}
		}

		const glm::vec3 y = site.Direction, spun = Turned(Unit(site.Face, Across(y)), y, Chance(site.Key, 6300) * kTau), z = Unit(spun - y * glm::dot(spun, y), Across(y)), x = glm::cross(y, z);
		const glm::vec3 base = site.Position - y * (length * part.Get(P::Sink));
		const auto place = [&](const glm::vec3& p) { return base + x * p.x + y * p.y + z * p.z; };
		const float random = Chance(site.Key, 6301), low = habit == Habit::Double ? 0.0f : 0.0f;
		const size_t index = w.SurfaceOf(part, Skin::Outside);
		Surface& s = w.Out.Surfaces[index];
		Piece piece;
		piece.Of = &part;
		piece.Key = site.Key;
		piece.Length = length;
		piece.Sway = site.Sway;
		piece.Moment = site.Moment;
		piece.Scale = site.Scale;
		piece.Surface = index;
		piece.FirstIndex = s.Indices.size();
		for (size_t f = 0; f < planes.size(); f++) {
			const std::vector<glm::vec3> face = Face(planes, f, (length + radius) * 4.0f);
			if (face.empty()) continue;
			glm::vec3 middle(0.0f);
			for (const glm::vec3& p : face) middle += p;
			middle /= static_cast<float>(face.size());
			const glm::vec3 local = planes[f].Normal, n = x * local.x + y * local.y + z * local.z, a = Unit(glm::cross(glm::vec3(0, 1, 0), local), Across(local)), b = glm::cross(local, a);
			const auto vertex = [&](const glm::vec3& p, float edge) {
				const float height = glm::clamp((p.y - low) / length, 0.0f, 1.0f);
				return AddVertex(s, place(p), n, { glm::dot(p, a), glm::dot(p, b) }, { random, height }, { edge, height, 0.0f, 1.0f });
			};
			const uint32_t center = vertex(middle, 0.0f), rim = center + 1;
			for (const glm::vec3& p : face) vertex(p, 1.0f);
			for (uint32_t i = 0; i < face.size(); i++) s.Indices.insert(s.Indices.end(), { center, rim + i, rim + (i + 1) % static_cast<uint32_t>(face.size()) });
		}
		piece.IndexCount = s.Indices.size() - piece.FirstIndex;
		const float thick = habit == Habit::Blade ? radius * 0.4f : radius;
		piece.Line = { { base, y, x, thick, 0.0f, 0.0f }, { base + y * (length * (1.0f - part.Get(P::TipLength))), y, x, thick, length * (1.0f - part.Get(P::TipLength)), 1.0f - part.Get(P::TipLength) }, { base + y * length, y, x, thick * 0.1f, length, 1.0f } };
		pieces.push_back(std::move(piece));
	}

}
