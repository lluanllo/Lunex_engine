#include "stpch.h"
#include "Pieces.h"
#include "Nature/Scan.h"

#include <algorithm>
#include <cmath>

// Trunks, branches, roots, stalks, tentacles: a line that grows step by step, and a skin around it

namespace Lunex::Nature {

	namespace {
		enum Question : uint32_t { Bow = 2000, Drift, Turns, Splinter };

		// The state of a tip that is growing
		struct Growing {
			Station Now;
			float T = 0.0f, Thick = 1.0f;      // how much of the radius of the stem this arm has
			int Fork = 0;                      // the next one
			uint64_t Key = 0;
			glm::vec3 Leaning{ 0.0f };         // axis it turns away on after a fork
			float Lean = 0.0f;                 // radians still to turn
		};

		struct Stem {
			const Part& Of;
			const Site& At;
			float Length, Radius, Detail;
			uint32_t Seed;
			int Sides, Steps;
			std::shared_ptr<const Scan> Bark;     // the photograph of its skin, if it has one
			float Deep = 0.0f;                    // meters of its relief that the mesh has
			glm::vec3 BendAxis;

			float RadiusAt(float t) const {
				const float tip = Of.Get(P::TipRadius);
				float r = Radius * Of.Profile.At(t) * glm::mix(1.0f, tip, t);
				if (Of.As<StemEnd>(P::End) == StemEnd::Point) r *= std::sqrt(std::max(0.0f, 1.0f - std::pow(t, 14.0f)));
				return std::max(r, Radius * 0.004f);
			}
			// The skin at an angle: 1 is the plain radius
			float Skin(float around, float t, const glm::vec3& where) const {
				float k = 1.0f;
				const int ridges = Of.Int(P::Ridges);
				const float flare = Of.Get(P::Flare) * std::exp(-t * Length / std::max(Radius * Of.Get(P::FlareHeight), 1e-5f));
				float fold = 0.0f;
				if (ridges > 0) {
					const float drift = Noise(glm::vec3(std::cos(around) * 1.3f, std::sin(around) * 1.3f, t * Length / Radius * 0.12f), Seed) * 0.9f;
					fold = std::pow(std::abs(std::sin((around * ridges + drift) * 0.5f)), 0.6f);   // 1 on the ridge, 0 in the groove
					k -= Of.Get(P::RidgeDepth) * (1.0f - fold) * (1.0f - Smooth(Of.Get(P::RidgeRise) * 0.6f, Of.Get(P::RidgeRise) + 0.01f, t));
				}
				// (with ridges the foot goes out by them: roots)
				k += flare * (ridges > 0 ? glm::mix(0.25f, 1.35f, fold * fold) : 1.0f + 0.35f * Noise(glm::vec3(std::cos(around), std::sin(around), 0.0f) * 1.7f, Seed + 5u));
				if (const float lumps = Of.Get(P::Lumps); lumps > 0.0f) k += lumps * 0.6f * Fractal(where / (Radius * Of.Get(P::LumpSize)), 3, Seed + 9u);
				return std::max(k, 0.06f);
			}
		};

		// One step of the way
		void Advance(const Stem& stem, Growing& g, float step, float dt) {
			const Part& part = stem.Of;
			glm::vec3 d = g.Now.Along;
			const auto turn = [&](const glm::vec3& axis, float angle) {
				d = Unit(Turned(d, axis, angle), d);
				g.Now.Side = Turned(g.Now.Side, axis, angle);
			};
			if (const float bend = part.Get(P::Bend); bend != 0.0f) turn(stem.BendAxis, glm::radians(bend) * dt);
			// (all of it near the tip)
			if (const float curl = part.Get(P::Curl); curl != 0.0f) turn(stem.BendAxis, glm::radians(curl) * 4.0f * g.T * g.T * g.T * dt);
			if (const float coil = part.Get(P::Coil); coil != 0.0f) {
				// Around the way it began: the direction goes round a cone
				const float width = glm::radians(part.Get(P::CoilWidth)), at = g.T * coil * kTau, next = (g.T + dt) * coil * kTau;
				const glm::vec3 axis = stem.At.Direction, a = Across(axis), b = glm::cross(axis, a);
				const glm::vec3 from = Unit(axis * std::cos(width) + (a * std::cos(at) + b * std::sin(at)) * std::sin(width));
				const glm::vec3 to = Unit(axis * std::cos(width) + (a * std::cos(next) + b * std::sin(next)) * std::sin(width));
				const glm::vec3 round = glm::cross(from, to);
				if (glm::length(round) > 1e-7f) turn(Unit(round), std::acos(glm::clamp(glm::dot(from, to), -1.0f, 1.0f)));
			}
			if (const float wander = part.Get(P::Wander); wander > 0.0f) {
				const float at = g.T * part.Get(P::WanderSize);
				const glm::vec3 other = glm::cross(d, g.Now.Side);
				const uint32_t seed = static_cast<uint32_t>(g.Key);
				const float much = glm::radians(wander) * dt * 3.0f;
				turn(g.Now.Side, Noise(glm::vec3(at, 0.5f, 3.3f), seed) * much);
				turn(other, Noise(glm::vec3(at, 7.5f, 1.3f), seed + 11u) * much);
			}
			const glm::vec3 level = glm::cross(d, glm::vec3(0, 1, 0));   // turning on it goes up
			const float flat = glm::length(level);
			if (flat > 1e-4f) {
				const float light = part.Get(P::Light);
				if (light != 0.0f) turn(level / flat, light * flat * dt * 2.6f);
				if (const float weight = part.Get(P::Weight); weight > 0.0f) turn(level / flat, -weight * flat * (0.4f + 1.6f * g.T) * dt * 1.9f);
			}
			if (const float creep = part.Get(P::Creep); creep > 0.0f) {
				const float y = g.Now.Position.y - g.Now.Radius * 0.4f, ahead = y + d.y * step * 2.0f;
				const float pull = ahead < 0.0f ? 0.65f : creep > 0.1f ? 1.0f - std::exp(-creep * dt * 14.0f) : 0.0f;
				if (pull > 0.0f) {
					const float slope = glm::clamp(-y / (stem.Length * 0.05f), -0.9f, 0.9f);
					const glm::vec3 flat = Unit(glm::vec3(d.x, 0.0f, d.z), glm::vec3(g.Now.Side.x, 0.0f, g.Now.Side.z));
					const glm::vec3 to = Unit(glm::mix(d, Unit(flat + glm::vec3(0, slope, 0)), pull), d);
					const glm::vec3 axis = glm::cross(d, to);
					if (glm::length(axis) > 1e-6f) turn(Unit(axis), std::asin(glm::clamp(glm::length(axis), 0.0f, 1.0f)));
				}
			}
			if (g.Lean > 1e-4f) {
				const float now = std::min(g.Lean, std::max(g.Lean * 0.45f, 0.03f));
				turn(g.Leaning, now);
				g.Lean -= now;
			}
			g.Now.Position += d * step;
			g.Now.Along = d;
			g.Now.Side = Unit(g.Now.Side - d * glm::dot(d, g.Now.Side), Across(d));
			g.Now.Distance += step;
			g.T += dt;
		}

		void Cap(Workshop& w, const Stem& stem, const std::vector<glm::vec3>& ring, const Station& at, float hollow, bool start, const glm::vec4& color, float random) {
			// A disc with some rings of its own; the hollow goes in as a well
			Surface& s = w.Out.Surfaces[w.SurfaceOf(stem.Of, Skin::Inside)];
			const glm::vec3 out = start ? -at.Along : at.Along;
			const int sides = static_cast<int>(ring.size());
			const float r = std::max(at.Radius, 1e-5f);
			const glm::vec3 other = glm::cross(at.Along, at.Side);
			const bool broken = !start && stem.Of.As<StemEnd>(P::End) == StemEnd::Broken;
			std::vector<uint32_t> last;
			const int rings = hollow > 0.0f ? 3 : broken ? 4 : 2;
			for (int i = 0; i <= rings; i++) {
				std::vector<uint32_t> now(sides);
				const float k = hollow > 0.0f ? (i == 0 ? 1.0f : hollow) : 1.0f - static_cast<float>(i) / rings;
				for (int a = 0; a < sides; a++) {
					glm::vec3 p = at.Position + (ring[a] - at.Position) * k;
					if (hollow > 0.0f && i >= 2) p -= out * (r * (i == 2 ? 0.7f : 6.0f));
					if (broken && k > 0.0f && i > 0) p += out * r * (0.9f * Chance(Mix(stem.At.Key, a * 13 + i), Splinter) - 0.35f);
					const glm::vec3 flat = p - at.Position;
					glm::vec3 n = out;
					if (hollow > 0.0f && i >= 1) n = i == 1 ? Unit(out - Unit(flat, out) * 0.6f) : Unit(at.Position - ring[a]);
					now[a] = AddVertex(s, p, n, glm::vec2(glm::dot(flat, at.Side), glm::dot(flat, other)) / r, { random, k }, glm::vec4(glm::vec3(color), color.a * (i >= 2 && hollow > 0.0f ? 0.25f : 1.0f)));
				}
				if (i > 0) for (int a = 0; a < sides; a++) {
					const int b = (a + 1) % sides;
					if (start) s.Indices.insert(s.Indices.end(), { last[a], now[a], last[b], last[b], now[a], now[b] });
					else s.Indices.insert(s.Indices.end(), { last[a], last[b], now[a], last[b], now[b], now[a] });
				}
				last = std::move(now);
			}
		}

		void Skinned(Workshop& w, const Stem& stem, Piece& piece, bool root) {
			const Part& part = stem.Of;
			const float random = Chance(stem.At.Key, 77);
			const float flat = 1.0f - part.Get(P::Flat);
			const bool relief = part.Get(P::Lumps) > 0.0f || part.Get(P::Flare) > 0.0f || part.Int(P::Ridges) > 0;
			// How its photograph goes around it: whole times, or there and back when it is too thin for one
			const float girth = kTau * (root ? stem.Radius : piece.Line.front().Radius) * w.Of.Size, picture = stem.Bark ? stem.Bark->Meters.x * part.Get(P::PatternSize) : 1.0f;
			const float times = girth / picture > 0.7f ? std::max(1.0f, std::round(girth / picture)) : std::max(girth / picture, 0.12f);
			const bool mirrored = girth / picture <= 0.7f;
			const glm::vec2 begin(Chance(piece.Key, 79), Chance(piece.Key, 80));
			const auto image = [&](float around, float along) { return begin + glm::vec2(times * (mirrored ? std::min(around, 1.0f - around) : around), along); };
			// The stations that are needed: where it turns or its thickness changes
			// (what is thin may turn more between two of them: nobody sees it)
			const float thin = std::exp(-25.0f * stem.Radius * w.Of.Size), slack = (0.16f + 0.2f * thin) / stem.Detail, longest = (14.0f + 50.0f * thin) / stem.Detail;
			std::vector<size_t> kept{ 0 };
			for (size_t i = 1; i + 1 < piece.Line.size(); i++) {
				const Station &a = piece.Line[kept.back()], &b = piece.Line[i], &c = piece.Line[i + 1];
				const float turned = glm::dot(a.Along, c.Along), run = (c.Distance - a.Distance) / std::max(b.Radius, 1e-5f);
				if (turned < std::cos(std::min(slack, 1.2f)) || std::abs(a.Radius - c.Radius) > slack * std::max(stem.Radius * 0.6f, a.Radius) || (relief && run > 1.1f / stem.Detail) || run > longest) kept.push_back(i);
			}
			kept.push_back(piece.Line.size() - 1);
			std::vector<Station> line;
			for (size_t k : kept) line.push_back(piece.Line[k]);
			if (stem.Deep > 0.0f) {   // (its relief needs them all)
				const float whole = piece.Line.back().Distance, gap = girth / w.Of.Size / stem.Sides;
				const int many = std::clamp(static_cast<int>(whole / std::max(gap, 1e-5f)), 4, 1200);
				line.clear();
				for (int i = 0; i <= many; i++) line.push_back(piece.At(glm::mix(piece.T0, piece.T1, static_cast<float>(i) / many)));
				line.front() = piece.Line.front(); line.back() = piece.Line.back();
			}
			std::vector<float> along(line.size(), 0.0f);   // of the picture
			if (stem.Bark) for (size_t i = 1; i < line.size(); i++) {
				const float r = std::max((line[i].Radius + line[i - 1].Radius) * 0.5f, line.front().Radius * 0.35f);
				along[i] = along[i - 1] + (line[i].Distance - line[i - 1].Distance) * times * stem.Bark->Meters.x / (kTau * std::max(r, 1e-5f) * stem.Bark->Meters.y);
			}

			const size_t index = w.SurfaceOf(part, Skin::Outside);
			Surface& s = w.Out.Surfaces[index];
			piece.Surface = index;
			piece.FirstIndex = s.Indices.size();
			const int sides = stem.Sides, columns = sides + 1;
			const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
			std::vector<std::vector<glm::vec3>> rings;
			for (size_t k = 0; k < line.size(); k++) {
				const Station& at = line[k];
				const glm::vec3 other = glm::cross(at.Along, at.Side);
				std::vector<glm::vec3> ring(sides);
				for (int a = 0; a < sides; a++) {
					const float around = kTau * a / sides;
					const glm::vec3 away = at.Side * std::cos(around) + other * (std::sin(around) * flat);
					float reach = at.Radius * (relief ? stem.Skin(around, at.T, at.Position + away * at.Radius) : 1.0f);
					if (stem.Deep > 0.0f) reach += stem.Bark->ReliefAt(image(static_cast<float>(a) / sides, along[k])) * std::min(stem.Deep, at.Radius * 0.3f);
					ring[a] = at.Position + away * reach;
				}
				rings.push_back(std::move(ring));
			}
			const int count = static_cast<int>(rings.size());
			for (int i = 0; i < count; i++) {
				const Station& at = line[i];
				const float sway = piece.SwayAt(at.T);
				for (int a = 0; a < columns; a++) {
					const int here = a % sides, next = (a + 1) % sides, before = (a + sides - 1) % sides;
					const glm::vec3 round = rings[i][next] - rings[i][before], up = rings[std::min(i + 1, count - 1)][here] - rings[std::max(i - 1, 0)][here];
					const glm::vec3 n = Unit(glm::cross(round, up), Unit(rings[i][here] - at.Position));
					// (what is in a groove gets less light)
					const float light = relief ? glm::clamp(glm::length(rings[i][here] - at.Position) / std::max(at.Radius * (1.0f + part.Get(P::Flare) * 0.5f), 1e-5f), 0.35f, 1.0f) : 1.0f;
					AddVertex(s, rings[i][here], n, stem.Bark ? image(static_cast<float>(a) / sides, along[i]) : glm::vec2(static_cast<float>(a) / sides, at.Distance + piece.T0 * piece.Length), { random, at.Radius }, { sway, piece.Moment, -at.T, light });
				}
			}
			for (int i = 0; i + 1 < count; i++) for (int a = 0; a < sides; a++) {
				const uint32_t p = first + i * columns + a, q = p + columns;
				s.Indices.insert(s.Indices.end(), { p, p + 1, q, p + 1, q + 1, q });
			}
			piece.IndexCount = s.Indices.size() - piece.FirstIndex;
			// Its ends
			const Station& tip = piece.Line.back();
			const StemEnd end = part.As<StemEnd>(P::End);
			const glm::vec4 color(piece.SwayAt(tip.T), piece.Moment, 0.0f, 1.0f), rootColor(piece.SwayAt(piece.T0), piece.Moment, 0.0f, 1.0f);
			if (end == StemEnd::Round) {
				Surface& skin = w.Out.Surfaces[index];
				const uint32_t rim = first + (count - 1) * columns;
				uint32_t last = rim;
				for (int ring = 1; ring <= 3; ring++) {
					const float lift = ring * kPi / 6.0f;
					const uint32_t now = static_cast<uint32_t>(skin.Vertices.size());
					for (int a = 0; a < columns; a++) {
						const glm::vec3 away = rings.back()[a % sides] - tip.Position;
						const glm::vec3 p = tip.Position + away * std::cos(lift) + tip.Along * (tip.Radius * std::sin(lift));
						AddVertex(skin, p, Unit(away * std::cos(lift) + tip.Along * (glm::length(away) * std::sin(lift))), stem.Bark ? image(static_cast<float>(a) / sides, along.back() + lift * 0.1f) : glm::vec2(static_cast<float>(a) / sides, tip.Distance + tip.Radius * lift), { random, tip.Radius }, skin.Vertices[rim + a].Color);
					}
					for (int a = 0; a < sides; a++) skin.Indices.insert(skin.Indices.end(), { last + a, last + a + 1, now + a, last + a + 1, now + a + 1, now + a });
					last = now;
				}
				piece.IndexCount = skin.Indices.size() - piece.FirstIndex;
			}
			else if (end != StemEnd::Point && piece.T1 > 0.999f) Cap(w, stem, rings.back(), tip, part.Get(P::Hollow), false, color, random);
			// (a fallen trunk shows its other end too)
			if (root && part.On == 0 && end != StemEnd::Point && stem.At.Direction.y < 0.8f) Cap(w, stem, rings.front(), piece.Line.front(), part.Get(P::Hollow), true, rootColor, random);
		}
	}

	void MakeStem(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		const bool child = part.On != 0;
		const Part* host = child ? w.Of.Find(part.On) : nullptr;
		const bool onStem = host && host->Is == Kind::Stem;   // (on the rest, meters)
		Stem stem{ part, site };
		stem.Length = part.Get(P::Length) * (onStem ? site.HostLength : 1.0f) * site.Scale;
		stem.Radius = part.Get(P::Radius) * (onStem ? std::min(site.HostRadius, site.HostRadius * std::sqrt(std::max(site.Scale, 0.05f))) : site.Scale);
		if (stem.Length < 1e-4f || stem.Radius < 1e-5f) return;
		stem.Detail = part.Get(P::Detail) * w.Of.Detail;
		stem.Seed = static_cast<uint32_t>(site.Key >> 7);
		const int ridges = part.Int(P::Ridges);
		stem.Sides = static_cast<int>(std::round((3.0f + 17.0f * std::pow(stem.Radius * w.Of.Size * 2.4f, 0.8f)) * std::sqrt(stem.Detail)));
		if (ridges > 0 || part.Get(P::Lumps) > 0.0f) stem.Sides = std::max(stem.Sides, static_cast<int>(std::min(ridges, 24) * 5 * std::sqrt(stem.Detail)));
		stem.Sides = std::clamp(stem.Sides, 3, 160);
		stem.Bark = FindScan(part.Scan);
		if (stem.Bark && !stem.Bark->Skin) stem.Bark = nullptr;
		if (const float girth = kTau * stem.Radius * w.Of.Size; stem.Bark && !stem.Bark->Relief.empty() && part.Get(P::Relief) > 0.0f && girth > 0.35f) {
			stem.Deep = stem.Bark->Depth * part.Get(P::Relief) * part.Get(P::PatternSize) / w.Of.Size;
			stem.Sides = std::clamp(static_cast<int>(girth * (1.0f + part.Get(P::Flare) * 0.5f) / 0.03f * std::sqrt(stem.Detail)), stem.Sides, 260);
		}
		const float turns = (std::abs(part.Get(P::Bend)) + std::abs(part.Get(P::Curl)) * 2.0f + part.Get(P::Wander) * part.Get(P::WanderSize) + std::abs(part.Get(P::Coil)) * 360.0f * std::sin(glm::radians(part.Get(P::CoilWidth)))) / 9.0f;
		stem.Steps = std::clamp(static_cast<int>((6.0f + turns + stem.Length / (stem.Radius * 5.0f)) * std::sqrt(stem.Detail)), 5, 240);
		stem.BendAxis = Unit(glm::cross(site.Direction, site.Face), Across(site.Direction));

		// What is slender gives way: a flower and a birch do, an oak does not. What lies on the ground cannot
		const float slender = std::max(stem.Length / stem.Radius - 20.0f, 0.0f);
		float bend = stem.Length * std::clamp(1e-5f * slender * slender, onStem ? 0.03f : 0.0f, 0.35f) * (1.0f - part.Get(P::Creep));
		if (!child) bend *= glm::smoothstep(0.1f, 0.5f, site.Direction.y);

		const int forks = part.Int(P::Forks);
		// The first fork leaves some trunk
		const auto forkAt = [&](int i) { return 0.28f + 0.6f * i / std::max(forks, 1); };
		std::vector<Growing> arms(1);
		Growing& trunk = arms[0];
		trunk.Now.Position = site.Position;
		if (!child) {
			// Lying: on the ground, not half in it
			trunk.Now.Position.y += stem.Radius * std::sin(std::acos(glm::clamp(site.Direction.y, -1.0f, 1.0f))) * (1.0f - 2.0f * part.Get(P::Sink));
			if (site.Direction.y < 0.5f && part.Get(P::Area) == 0.0f) trunk.Now.Position -= glm::vec3(site.Direction.x, 0, site.Direction.z) * (stem.Length * 0.5f);
			else if (site.Direction.y >= 0.5f) trunk.Now.Position.y -= stem.Radius * 0.5f;   // (its foot is in the ground)
		}
		trunk.Now.Along = site.Direction;
		trunk.Now.Side = Unit(site.Face - site.Direction * glm::dot(site.Face, site.Direction), Across(site.Direction));
		trunk.Now.Radius = stem.RadiusAt(0.0f);
		trunk.Key = site.Key;

		for (size_t a = 0; a < arms.size() && a < 64; a++) {
			Growing g = arms[a];
			Piece piece;
			piece.Of = &part;
			piece.Key = g.Key;
			piece.T0 = g.T;
			piece.Length = stem.Length;
			piece.Sway = site.Sway;
			piece.Bend = bend;
			piece.Moment = site.Moment;
			piece.Scale = onStem ? 1.0f : site.Scale;
			g.Now.Distance = 0.0f;
			g.Now.T = g.T;
			piece.Line.push_back(g.Now);
			const float dt = 1.0f / stem.Steps;
			float thick = g.Thick * (a == 0 ? 1.0f : 1.12f);   // (an arm comes out of the trunk little by little)
			while (g.T < 1.0f - dt * 0.5f) {
				if (g.Fork < forks && g.T >= forkAt(g.Fork)) {
					// Pipes: the two arms together have the section of the one they come from
					const float share = 0.5f + Either(g.Key, Turns + g.Fork) * 0.12f, angle = glm::radians(part.Get(P::ForkAngle)) * (1.0f + Either(g.Key, Bow + g.Fork) * 0.25f);
					const glm::vec3 axis = Turned(g.Now.Side, g.Now.Along, Chance(g.Key, Drift + g.Fork) * kPi);
					Growing other = g;
					g.Fork++; other.Fork++;
					other.Key = Mix(g.Key, 900 + g.Fork);
					g.Thick *= std::sqrt(share); other.Thick *= std::sqrt(1.0f - share);
					g.Leaning = axis; g.Lean = angle * (1.0f - share);
					other.Leaning = -axis; other.Lean = angle * share;
					arms.push_back(other);
				}
				Advance(stem, g, stem.Length * dt, dt);
				thick += (g.Thick - thick) * 0.4f;
				g.Now.T = std::min(g.T, 1.0f);
				g.Now.Radius = stem.RadiusAt(g.Now.T) * thick;
				piece.Line.push_back(g.Now);
			}
			piece.Line.back().T = 1.0f;
			if (piece.Line.size() < 2) continue;
			// Where it comes out of what it grows on it is wider
			if (child && a == 0 && piece.Line.size() > 3) piece.Line[0].Radius = std::min(piece.Line[0].Radius * 1.35f, std::max(site.HostRadius, piece.Line[0].Radius));
			Skinned(w, stem, piece, a == 0);
			pieces.push_back(std::move(piece));
		}
	}

}
