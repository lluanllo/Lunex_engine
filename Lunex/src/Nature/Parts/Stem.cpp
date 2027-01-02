#include "stpch.h"
#include "Pieces.h"
#include "Nature/Scan.h"

#include <algorithm>
#include <array>
#include <cmath>

// Trunks, branches, roots, stalks, tentacles: a line that grows step by step, and a skin around it

namespace Lunex::Nature {

	namespace {
		enum Question : uint32_t { Bow = 2000, Drift, Turns, Splinter, KnotAt = 2100, SplitAt = 2600, OpenTo = 2900 };

		// The state of a tip that is growing
		struct Growing {
			Station Now;
			float T = 0.0f, Thick = 1.0f;      // how much of the radius of the stem this arm has
			int Fork = 0;                      // the next one
			uint64_t Key = 0;
			glm::vec3 Leaning{ 0.0f };         // axis it turns away on after a fork
			float Lean = 0.0f;                 // radians still to turn
			glm::vec3 JoinAt{ 0.0f }, JoinAlong{ 0, 1, 0 };   // the arm it forked from, there
			float JoinRadius = 0.0f, JoinLeft = 1e9f;
		};

		// What an arm comes out of: a stretch of middle line and its radius there (0: nothing)
		struct Join { glm::vec3 At{ 0.0f }, Along{ 0, 1, 0 }; float Radius = 0.0f, Left = 1e9f; };   // Left: where its blunt end is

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

		float Around(float angle) { return angle - kTau * std::round(angle / kTau); }   // -pi..pi
		float Bell(float x) { return std::exp(-x * x); }

		// What happened to the wood of one arm: the branches it lost, the cracks of drying, the bark that fell, its rotten heart
		struct Wood {
			struct Knot { float Angle, Distance, Size; bool Hole; };
			struct Split { float Angle, Distance, Half, Wide; };
			std::vector<Knot> Knots;
			std::vector<Split> Splits;
			const Stem& Of;
			uint32_t Seed;
			float Length, Radius, T0, T1;
			float Twist, Bare, Hollow, Low = 0.0f, High = 0.0f;   // the hollow goes from Low to High (T)
			float Open = 0.0f, OpenAngle = 0.0f, OpenLow = 0.0f, OpenHigh = 0.0f, Jag = 0.0f;
			bool OpenFoot = false, OpenTip = false, BrokenFoot = false, BrokenTip = false;

			Wood(const Stem& stem, const Piece& piece, bool root) : Of(stem), Seed(static_cast<uint32_t>(piece.Key >> 9)), Length(piece.Length), Radius(piece.Line.front().Radius), T0(piece.T0), T1(piece.T1) {
				const Part& part = stem.Of;
				Twist = part.Get(P::Twist);
				Bare = part.Get(P::Bare);
				Hollow = part.Get(P::Hollow);
				const float share = T1 - T0;
				const int knots = static_cast<int>(std::ceil(part.Int(P::Knots) * share - 0.01f));
				for (int i = 0; i < knots; i++) {
					const float t = glm::mix(T0, T1, 0.03f + 0.94f * (i + Chance(piece.Key, KnotAt + i * 4)) / knots);
					const float size = part.Get(P::KnotSize) * piece.At(t).Radius * std::exp2(Either(piece.Key, KnotAt + i * 4 + 2) * 0.8f);
					Knots.push_back({ i * 2.39996f + Either(piece.Key, KnotAt + i * 4 + 1) * 1.1f, t * Length, size, Chance(piece.Key, KnotAt + i * 4 + 3) < part.Get(P::KnotHoles) });
				}
				const int splits = part.Int(P::Splits);
				for (int i = 0; i < splits; i++)
					Splits.push_back({ (i + 0.8f * Chance(piece.Key, SplitAt + i * 4)) * kTau / splits, glm::mix(T0, T1, Chance(piece.Key, SplitAt + i * 4 + 1)) * Length, Length * share * (0.1f + 0.3f * Chance(piece.Key, SplitAt + i * 4 + 2)), 0.045f + 0.05f * Chance(piece.Key, SplitAt + i * 4 + 3) });
				const StemEnd end = part.As<StemEnd>(P::End);
				const bool cut = end == StemEnd::Sawn || end == StemEnd::Broken, tip = T1 > 0.999f, lying = root && part.On == 0 && stem.At.Direction.y < 0.8f;
				Jag = part.Get(P::Splinters);
				BrokenTip = tip && end == StemEnd::Broken && Jag > 0.0f;
				BrokenFoot = lying && end == StemEnd::Broken && Jag > 0.0f;
				if (!IsOpen(part)) { Hollow = 0.0f; return; }
				const float tunnel = part.Get(P::Tunnel);
				Low = 1.0f; High = 0.0f;
				if (tunnel > 0.01f && cut && tip) { OpenTip = true; High = T1; Low = glm::mix(T1, T0, tunnel); }
				if (tunnel > 0.99f && lying) { OpenFoot = true; Low = T0; }
				if (Open = part.Get(P::Open); Open > 0.01f) {
					const float half = part.Get(P::OpenLength) * 0.5f, more = Radius * 0.8f / std::max(Length, 1e-4f);
					OpenLow = part.Get(P::OpenAt) - half; OpenHigh = part.Get(P::OpenAt) + half;
					Low = std::min(Low, std::max(OpenLow - more, T0)); High = std::max(High, std::min(OpenHigh + more, T1));
					const Station& at = piece.Line.front();
					const glm::vec3 other = glm::cross(at.Along, at.Side);
					// (what lies opens to the sky or to a side: under it nobody would see it)
					OpenAngle = lying ? std::atan2(other.y, at.Side.y) + Either(stem.At.Key, OpenTo) * 1.3f : Chance(stem.At.Key, OpenTo) * kTau;
				}
				else Open = 0.0f;
				if (High <= Low) Hollow = 0.0f;
			}
			bool Plain() const { return Knots.empty() && Splits.empty() && Bare <= 0.0f && Hollow <= 0.0f && !BrokenTip && !BrokenFoot; }

			// Half of the angle that is missing there
			float Gap(float t, float distance) const {
				if (Open <= 0.0f) return 0.0f;
				const float x = (t - OpenLow) / std::max(OpenHigh - OpenLow, 1e-4f);
				if (x <= 0.0f && OpenLow > T0 || x >= 1.0f && OpenHigh < T1) return 0.0f;
				const float in = std::pow(std::max(0.0f, std::min(OpenLow <= T0 ? 1.0f : x * 2.0f, OpenHigh >= T1 ? 1.0f : 2.0f - x * 2.0f)), 0.55f), s = distance / Radius;
				const float torn = 1.0f + 0.32f * Noise(glm::vec3(s * 0.8f, 3.0f, 0.0f), Seed + 201u) + 0.16f * Noise(glm::vec3(s * 3.1f, 9.0f, 0.0f), Seed + 202u);
				return glm::clamp(Open * kPi * 0.92f * std::min(in, 1.0f) * torn, 0.0f, kPi * 0.95f);
			}
			// Of the radius that is empty there
			float Empty(float t, float angle, float distance) const {
				if (Hollow <= 0.0f || t < Low || t > High) return 0.0f;
				const float more = Radius * 1.2f / std::max(Length, 1e-4f), foot = OpenFoot || Low <= T0 && OpenLow <= T0 && Open > 0.0f ? 1.0f : std::sqrt(Smooth(0.0f, more, t - Low)), tip = OpenTip ? 1.0f : std::sqrt(Smooth(0.0f, more, High - t));
				const glm::vec3 q(std::cos(angle) * 1.4f, std::sin(angle) * 1.4f, distance / Radius * 0.7f);
				return std::min(Hollow * foot * tip * (1.0f + 0.16f * Noise(q, Seed + 210u) + 0.05f * Noise(q * 4.0f, Seed + 211u)), 0.97f);
			}
			bool IsBare(float angle, float distance) const {
				if (Bare <= 0.0f) return false;
				if (Bare >= 0.995f) return true;
				const glm::vec3 q(std::cos(angle) * 0.9f, std::sin(angle) * 0.9f, distance / Radius * 0.28f);
				return 0.5f + 0.85f * Noise(q, Seed + 220u) + 0.22f * Noise(q * 3.7f, Seed + 221u) + 0.08f * Noise(q * 11.0f, Seed + 222u) < Bare;
			}
			// How far it is broken in, 0..1
			float Broken(float angle, uint32_t which) const {
				const glm::vec3 q(std::cos(angle), std::sin(angle), 0.0f);
				const float spike = std::abs(Noise(q * 3.4f, Seed + 230u + which)), fine = std::abs(Noise(q * 11.0f, Seed + 232u + which));
				return glm::clamp(0.5f + 0.75f * Noise(q * 0.9f, Seed + 234u + which), 0.0f, 1.0f) * 0.55f + std::min(spike * 1.6f, 1.0f) * 0.3f + std::min(fine * 1.6f, 1.0f) * 0.15f;
			}
			// Meters that the skin moves there. `light`: what gets in; `grain`: how far the fibres go around it, in turns
			float Mark(float angle, float distance, float radius, float column, float& light, float& grain) const {
				float move = 0.0f;
				for (const Knot& k : Knots) {
					const float y = (distance - k.Distance) * 0.72f;
					if (std::abs(y) > k.Size * 2.2f) continue;
					const float x = Around(angle - k.Angle) * radius;
					if (std::abs(x) > k.Size * 2.2f) continue;
					const float turn = std::atan2(y, x), out = std::sqrt(x * x + y * y) / k.Size;
					const float d = out * (1.0f + 0.22f * Noise(glm::vec3(std::cos(turn) * 1.5f, std::sin(turn) * 1.5f, k.Distance * 7.0f), Seed + 240u));
					const float lip = Bell((d - 0.85f) / 0.34f), fade = 1.0f - Smooth(1.2f, 2.2f, out), wide = 0.16f * Bell(d * 0.8f);
					if (k.Hole) {
						const float in = 1.0f - Smooth(0.38f, 0.78f, d);
						move += k.Size * (0.4f * lip + wide) - std::min(radius * 0.72f, k.Size * 1.7f) * in;
						light *= glm::mix(1.0f, 0.08f, in);
					}
					else {
						const float in = 1.0f - Smooth(0.1f, 0.75f, d);
						move += k.Size * (0.34f * lip + wide - 0.2f * in + 0.035f * in * std::cos(d * 26.0f));
						light *= 1.0f - 0.5f * in * (0.7f + 0.3f * std::cos(d * 26.0f));
					}
					light *= 1.0f - 0.35f * Bell((d - 1.3f) / 0.2f) * fade;
					grain -= x * 0.75f / (0.75f + out * out) * fade / (kTau * radius);
				}
				for (const Split& s : Splits) {
					const float along = std::abs(distance - s.Distance) / s.Half;
					if (along >= 1.0f) continue;
					const float way = s.Angle + 0.16f * Noise(glm::vec3(distance / Radius * 0.9f, s.Angle * 5.0f, 0.0f), Seed + 250u) + 0.03f * Noise(glm::vec3(distance / Radius * 6.0f, s.Angle * 5.0f, 4.0f), Seed + 251u);
					const float window = 1.0f - Smooth(0.45f, 1.0f, along), in = Bell(Around(angle - way) / std::max(s.Wide * window, column * 0.9f)) * window;
					move -= Of.Of.Get(P::SplitDepth) * radius * 0.4f * in;
					light *= 1.0f - 0.8f * in * std::min(Of.Of.Get(P::SplitDepth) * 2.0f, 1.0f);
				}
				return move;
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
				const float y = g.Now.Position.y - g.Now.Radius * (part.On ? 0.4f - 1.7f * g.T : 0.4f), ahead = y + d.y * step * 2.0f;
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
			float sunk = 0.0f;
			for (const glm::vec3& p : ring) sunk += glm::dot(p - at.Position, at.Along) / ring.size();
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
					glm::vec3 p = at.Position + (ring[a] - at.Position) * k + at.Along * (sunk * (1.0f - k));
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

		void Skinned(Workshop& w, const Stem& stem, Piece& piece, bool root, const Join& join) {
			const Part& part = stem.Of;
			const Wood wood(stem, piece, root);
			const float random = Chance(stem.At.Key, 77);
			const float flat = 1.0f - part.Get(P::Flat);
			const bool relief = part.Get(P::Lumps) > 0.0f || part.Get(P::Flare) > 0.0f || part.Int(P::Ridges) > 0;
			// How its photograph goes around it: whole times, or there and back when it is too thin for one
			const float girth = kTau * (root ? stem.Radius : piece.Line.front().Radius) * w.Of.Size, picture = stem.Bark ? stem.Bark->Meters.x * part.Get(P::PatternSize) : 1.0f;
			const float times = girth / picture > 0.7f ? std::max(1.0f, std::round(girth / picture)) : std::max(girth / picture, 0.12f);
			const bool mirrored = girth / picture <= 0.7f;
			const glm::vec2 begin(Chance(piece.Key, 79), Chance(piece.Key, 80));
			const auto image = [&](float around, float along) {
				const float in = around - std::floor(around);
				return begin + glm::vec2(times * (mirrored ? std::min(in, 1.0f - in) : around), along);
			};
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
			if (stem.Deep > 0.0f || !wood.Plain()) {   // (its relief needs them all)
				const float whole = piece.Line.back().Distance, gap = girth / w.Of.Size / stem.Sides;
				line.assign(1, piece.Line.front());
				const auto place = [&](float distance) { line.push_back(piece.At(glm::mix(piece.T0, piece.T1, distance / whole))); };
				const bool torn = wood.Hollow > 0.0f || wood.Bare > 0.0f && wood.Bare < 0.995f;
				const float least = std::max(whole / 1200.0f, 1e-5f);
				for (float at = 0.0f;;) {
					// (close to each other only where there is something to see)
					float step = stem.Deep > 0.0f ? 1.0f : torn ? 1.3f : wood.Splits.empty() ? 5.0f : 3.0f;
					const float distance = piece.T0 * piece.Length + at;
					for (const Wood::Knot& k : wood.Knots) if (const float away = std::abs(distance - k.Distance); away < k.Size * 3.2f) step = 1.0f; else if (distance < k.Distance) step = std::min(step, std::max((away - k.Size * 3.1f) / gap, 1.0f));
					if (wood.BrokenFoot && at < stem.Radius || wood.BrokenTip && whole - at < stem.Radius) step = std::min(step, 1.3f);
					at += std::max(std::min(gap * step, whole * 0.25f), least);
					if (at > whole - std::min(gap * 0.5f, whole * 0.1f)) break;
					place(at);
				}
				line.push_back(piece.Line.back());
			}
			// Where it comes out of another it swells, and has stations close enough to melt into it
			const float collar = join.Radius > 0.0f ? part.Get(P::Collar) : 0.0f;
			if (collar > 0.0f && piece.Line.size() > 1) {
				const float whole = piece.Line.back().Distance;
				for (const float step : { 0.3f, 0.6f, 0.9f, 1.2f, 1.6f, 2.2f }) {
					const float at = join.Radius * step;
					if (at >= whole) break;
					const auto next = std::find_if(line.begin(), line.end(), [&](const Station& s) { return s.Distance >= at; });
					if (next != line.end() && next->Distance - at < join.Radius * 0.15f) continue;
					line.insert(next, piece.At(glm::mix(piece.T0, piece.T1, at / whole)));
				}
				const float own = std::max(piece.Line.front().Radius, 1e-5f);
				for (Station& s : line) s.Radius *= 1.0f + collar * 0.4f * std::exp(-std::max(0.0f, s.Distance - join.Radius * 0.6f) / (own * 1.5f));
			}
			std::vector<float> along(line.size(), 0.0f);   // of the picture
			if (stem.Bark) for (size_t i = 1; i < line.size(); i++) {
				const float r = std::max((line[i].Radius + line[i - 1].Radius) * 0.5f, line.front().Radius * 0.35f);
				along[i] = along[i - 1] + (line[i].Distance - line[i - 1].Distance) * times * stem.Bark->Meters.x / (kTau * std::max(r, 1e-5f) * stem.Bark->Meters.y);
			}

			const Skin skinOf = piece.Dead ? Skin::Bare : Skin::Outside;
			const size_t index = w.SurfaceOf(part, skinOf), woodIndex = wood.Plain() ? index : w.SurfaceOf(part, Skin::Bare);
			Surface& s = w.Out.Surfaces[index];
			piece.Surface = index;
			piece.FirstIndex = s.Indices.size();
			const int sides = stem.Sides, columns = sides + 1, count = static_cast<int>(line.size());
			const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
			// Every ring goes from one edge of the opening to the other: closed, they are the same place
			std::vector<std::vector<glm::vec3>> rings(count, std::vector<glm::vec3>(columns)), inner;
			std::vector<std::vector<float>> lights(count, std::vector<float>(columns, 1.0f)), grains(count, std::vector<float>(columns, 0.0f)), shifts(count, std::vector<float>(columns, 0.0f));
			std::vector<float> gaps(count, 0.0f);
			std::vector<uint8_t> hollow(count, 0);
			if (wood.Hollow > 0.0f) inner = rings;
			const float whole = piece.Line.back().Distance, tipRadius = piece.Line.back().Radius, from = wood.Open > 0.0f ? wood.OpenAngle : 0.0f;
			const auto angleOf = [&](int i, int a) { return from + gaps[i] + (kTau - 2.0f * gaps[i]) * a / sides; };
			const auto fraction = [&](int i, int a) { return angleOf(i, a) / kTau; };
			for (int k = 0; k < count; k++) {
				const Station& at = line[k];
				const glm::vec3 other = glm::cross(at.Along, at.Side);
				const float distance = at.T * piece.Length, twist = wood.Twist * at.T * kTau;
				gaps[k] = wood.Gap(at.T, distance);
				hollow[k] = wood.Hollow > 0.0f && at.T >= wood.Low - 1e-4f && at.T <= wood.High + 1e-4f;
				for (int a = 0; a < columns; a++) {
					if (a == sides && gaps[k] <= 0.0f) {
						rings[k][a] = rings[k][0]; lights[k][a] = lights[k][0]; grains[k][a] = grains[k][0]; shifts[k][a] = shifts[k][0];
						if (hollow[k]) inner[k][a] = inner[k][0];
						continue;
					}
					const float around = angleOf(k, a), fibre = around + twist;
					const glm::vec3 away = at.Side * std::cos(around) + other * (std::sin(around) * flat);
					float reach = at.Radius * (relief ? stem.Skin(fibre, at.T, at.Position + away * at.Radius) : 1.0f);
					const bool bare = wood.IsBare(around, distance);
					if (!wood.Knots.empty() || !wood.Splits.empty()) reach = std::max(reach + wood.Mark(fibre, distance, at.Radius, kTau / sides, lights[k][a], grains[k][a]), at.Radius * 0.08f);
					if (bare) reach -= std::min(at.Radius * 0.07f, 0.03f / w.Of.Size);
					else if (stem.Deep > 0.0f) reach += stem.Bark->ReliefAt(image(fibre / kTau + grains[k][a], along[k])) * std::min(stem.Deep, at.Radius * 0.3f);
					float shift = 0.0f, wedge = 0.0f;
					if (wood.BrokenTip) if (const float zone = wood.Jag * tipRadius * 2.4f, in = 1.0f - (whole - at.Distance) / std::max(zone, 1e-5f); in > 0.0f) { shift -= in * wood.Jag * tipRadius * 1.5f * wood.Broken(around, 0); wedge = in; }
					if (wood.BrokenFoot) if (const float zone = wood.Jag * at.Radius * 2.4f, in = 1.0f - at.Distance / std::max(zone, 1e-5f); in > 0.0f) { shift += in * wood.Jag * at.Radius * 1.5f * wood.Broken(around, 1); wedge = std::max(wedge, in); }
					shifts[k][a] = shift;
					rings[k][a] = at.Position + away * reach + at.Along * shift;
					if (hollow[k]) {   // (a splinter ends in an edge, not in a plank)
						const float empty = std::min(at.Radius * wood.Empty(at.T, around, distance), reach * 0.94f);
						inner[k][a] = at.Position + away * glm::mix(empty, reach * 0.985f, Smooth(0.0f, 1.0f, wedge)) + at.Along * shift;
					}
				}
			}
			// Smooth joint: what would be inside of the other arm lies on its skin, and near it the normals are its own
			std::vector<std::vector<glm::vec4>> melt;   // xyz: out of the other one; w: how much its normal counts
			if (collar > 0.0f) {
				melt.assign(count, std::vector<glm::vec4>(columns, glm::vec4(0.0f)));
				const glm::vec3 to = piece.Line.back().Position - join.At;
				const glm::vec3 away = Unit(to - join.Along * glm::dot(to, join.Along), Across(join.Along));
				const float soft = std::max(piece.Line.front().Radius, 1e-5f) * (0.4f + 0.8f * collar);
				for (int k = 0; k < count; k++) for (int a = 0; a < columns; a++) {
					const glm::vec3 offset = rings[k][a] - join.At;
					const float along_ = glm::dot(offset, join.Along);
					if (std::abs(along_) > join.Radius * 6.0f) continue;
					// (past a blunt end the other one is a dome, not a tube that goes on)
					const glm::vec3 radial = offset - join.Along * std::min(along_, join.Left);
					const float d = glm::length(radial);
					// (what would end on the far side comes to this one)
					const glm::vec3 way = d > 1e-6f && glm::dot(radial / d, away) > 0.3f ? radial / d : Unit(radial / std::max(d, 1e-6f) + away * 1.3f, away);
					if (d < join.Radius * 0.99f) rings[k][a] = join.At + join.Along * std::min(along_, join.Left) + way * (join.Radius * 0.99f);
					melt[k][a] = glm::vec4(way, collar * (1.0f - Smooth(0.0f, soft, d - join.Radius)));
				}
			}
			// The normal of a grid of points, from those around each one
			const auto normalAt = [&](const std::vector<std::vector<glm::vec3>>& grid, int i, int a, int low, int high, float way) {
				const bool closed = gaps[i] <= 0.0f;
				const int next = a < sides ? a + 1 : closed ? 1 : a, before = a > 0 ? a - 1 : closed ? sides - 1 : a;
				const glm::vec3 round = grid[i][next] - grid[i][before], up = grid[std::min(i + 1, high)][a] - grid[std::max(i - 1, low)][a];
				return Unit(glm::cross(round, up) * way, Unit(grid[i][a] - line[i].Position, line[i].Side) * way);
			};
			// (its picture goes with what is broken: it would be squeezed there)
			const auto perMeter = [&](int i) {
				const int j = std::min(i + 1, count - 1), h = std::max(j - 1, 0);
				return (along[j] - along[h]) / std::max(line[j].Distance - line[h].Distance, 1e-6f);
			};
			for (int i = 0; i < count; i++) {
				const Station& at = line[i];
				const float sway = piece.SwayAt(at.T);
				for (int a = 0; a < columns; a++) {
					// (what is in a groove gets less light)
					const float light = (relief ? glm::clamp(glm::length(rings[i][a] - at.Position) / std::max(at.Radius * (1.0f + part.Get(P::Flare) * 0.5f), 1e-5f), 0.35f, 1.0f) : 1.0f) * lights[i][a];
					const float turn = fraction(i, a) + wood.Twist * at.T + grains[i][a];
					glm::vec3 normal = normalAt(rings, i, a, 0, count - 1, 1.0f);
					if (!melt.empty()) normal = Unit(glm::mix(normal, glm::vec3(melt[i][a]), melt[i][a].w), normal);
					AddVertex(s, rings[i][a], normal, stem.Bark ? image(turn, along[i] + shifts[i][a] * perMeter(i)) : glm::vec2(turn, at.Distance + shifts[i][a] + piece.T0 * piece.Length), { random, at.Radius }, { sway, piece.Moment, -at.T, light });
				}
			}
			if (wood.Bare <= 0.0f) for (int i = 0; i + 1 < count; i++) for (int a = 0; a < sides; a++) {
				const uint32_t p = first + i * columns + a, q = p + columns;
				s.Indices.insert(s.Indices.end(), { p, p + 1, q, p + 1, q + 1, q });
			}
			else {
				// Where the bark fell, the same skin is wood
				Surface& under = w.Out.Surfaces[woodIndex];
				std::vector<uint32_t> copy(static_cast<size_t>(count) * columns, UINT32_MAX);
				const auto of = [&](int i, int a) {
					uint32_t& v = copy[static_cast<size_t>(i) * columns + a];
					if (v == UINT32_MAX) {
						Vertex now = s.Vertices[first + i * columns + a];
						now.TexCoords = { fraction(i, a) + wood.Twist * line[i].T + grains[i][a], line[i].Distance + shifts[i][a] + piece.T0 * piece.Length };
						v = static_cast<uint32_t>(under.Vertices.size());
						under.Vertices.push_back(now);
					}
					return v;
				};
				for (int i = 0; i + 1 < count; i++) for (int a = 0; a < sides; a++) {
					if (wood.IsBare((angleOf(i, a) + angleOf(i, a + 1)) * 0.5f, (line[i].T + line[i + 1].T) * 0.5f * piece.Length)) {
						const uint32_t v[4] = { of(i, a), of(i, a + 1), of(i + 1, a), of(i + 1, a + 1) };
						under.Indices.insert(under.Indices.end(), { v[0], v[1], v[2], v[1], v[3], v[2] });
						continue;
					}
					const uint32_t p = first + i * columns + a, q = p + columns;
					s.Indices.insert(s.Indices.end(), { p, p + 1, q, p + 1, q + 1, q });
				}
			}
			piece.IndexCount = s.Indices.size() - piece.FirstIndex;   // (`s` is not to be used from here: more surfaces may come)
			if (wood.Hollow > 0.0f) {
				// The inside of its wall, the edges of what is open, and its rims
				const int low = static_cast<int>(std::find(hollow.begin(), hollow.end(), 1) - hollow.begin()), high = static_cast<int>(hollow.rend() - std::find(hollow.rbegin(), hollow.rend(), 1)) - 1;
				Surface& under = w.Out.Surfaces[woodIndex];
				const uint32_t base = static_cast<uint32_t>(under.Vertices.size());
				const auto lightAt = [&](int i) {   // from the nearest way out
					float away = 1e9f;
					if (wood.OpenTip) away = whole - line[i].Distance;
					if (wood.OpenFoot) away = std::min(away, line[i].Distance);
					if (wood.Open > 0.0f) away = std::min(away, std::max({ 0.0f, wood.OpenLow - line[i].T, line[i].T - wood.OpenHigh }) * piece.Length);
					return glm::mix(0.12f, 0.8f, std::exp(-away / (stem.Radius * 3.0f)));
				};
				for (int i = low; i <= high; i++) for (int a = 0; a < columns; a++)
					AddVertex(under, inner[i][a], normalAt(inner, i, a, low, high, -1.0f), { fraction(i, a) + wood.Twist * line[i].T, line[i].Distance + shifts[i][a] }, { random, line[i].Radius }, { piece.SwayAt(line[i].T), piece.Moment, -line[i].T, lightAt(i) });
				for (int i = low; i < high; i++) for (int a = 0; a < sides; a++) {
					const uint32_t p = base + (i - low) * columns + a, q = p + columns;
					under.Indices.insert(under.Indices.end(), { p, q, p + 1, p + 1, q, q + 1 });
				}
				const auto edge = [&](Surface& to, const glm::vec3* a, const glm::vec3* b, const glm::vec3* c, const glm::vec3* d, const glm::vec3& out, const Station& u, const Station& v, float turn, bool rings) {
					// a-b outer to inner, c-d the next ones. (rings of a cut: around its middle)
					const glm::vec3 n = glm::cross(*b - *a, *c - *a) + glm::cross(*d - *b, *c - *b);
					if (glm::length(n) < 1e-14f) return;
					const bool right = glm::dot(n, out) > 0.0f;
					const glm::vec3 normal = Unit(n) * (right ? 1.0f : -1.0f);
					const auto add = [&](const glm::vec3& p, const Station& at, float in) {
						const glm::vec3 flat = p - at.Position;
						const glm::vec2 uv = rings ? glm::vec2(glm::dot(flat, at.Side), glm::dot(flat, glm::cross(at.Along, at.Side))) / std::max(at.Radius, 1e-5f) : glm::vec2(turn + in * 0.13f, at.Distance);
						return AddVertex(to, p, normal, uv, { random, rings ? 0.5f : at.Radius }, { piece.SwayAt(at.T), piece.Moment, -at.T, 1.0f - in * 0.3f });
					};
					const uint32_t p = add(*a, u, 0.0f), q = add(*b, u, 1.0f), r = add(*c, v, 0.0f), t = add(*d, v, 1.0f);
					if (right) to.Indices.insert(to.Indices.end(), { p, q, r, q, t, r });
					else to.Indices.insert(to.Indices.end(), { p, r, q, q, r, t });
				};
				for (int i = low; i < high; i++) {
					if (gaps[i] <= 0.0f && gaps[i + 1] <= 0.0f) continue;
					for (const int a : { 0, sides }) {
						const glm::vec3 middle = Turned(line[i].Side, line[i].Along, from), away = rings[i][a] - line[i].Position;
						const glm::vec3 tangent = Unit(glm::cross(line[i].Along, away)) * (a == 0 ? -1.0f : 1.0f);   // to where the wall is missing
						edge(under, &rings[i][a], &inner[i][a], &rings[i + 1][a], &inner[i + 1][a], glm::length(tangent) > 0.5f ? tangent : middle, line[i], line[i + 1], fraction(i, a), false);
					}
				}
				Surface& cut = w.Out.Surfaces[w.SurfaceOf(part, Skin::Inside)];
				for (int end = 0; end < 2; end++) {
					if (end == 0 ? !wood.OpenFoot : !wood.OpenTip) continue;
					const int i = end == 0 ? 0 : count - 1;
					for (int a = 0; a < sides; a++) edge(cut, &rings[i][a], &inner[i][a], &rings[i][a + 1], &inner[i][a + 1], line[i].Along * (end == 0 ? -1.0f : 1.0f), line[i], line[i], 0.0f, true);
				}
				// (a few of them are enough to walk on and to crawl through)
				if (root && part.On == 0) {
					const int stepA = std::max(1, sides / 16), stepI = std::max(1, count / 14);
					for (int i = 0; i + 1 < count; i += stepI) for (int a = 0; a < sides; a += stepA) {
						const int j = std::min(i + stepI, count - 1), b = std::min(a + stepA, sides);
						const auto wall = [&](const std::vector<std::vector<glm::vec3>>& grid, bool turned) {
							const glm::vec3 p[4] = { grid[i][a], grid[i][b], grid[j][a], grid[j][b] };
							for (const int k : turned ? std::array{ 0, 2, 1, 1, 2, 3 } : std::array{ 0, 1, 2, 1, 3, 2 }) w.Out.Walls.push_back(p[k]);
						};
						wall(rings, false);
						if (hollow[i] && hollow[j]) wall(inner, true);
					}
				}
			}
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
						const glm::vec3 away = rings.back()[a] - tip.Position;
						const glm::vec3 p = tip.Position + away * std::cos(lift) + tip.Along * (tip.Radius * std::sin(lift));
						AddVertex(skin, p, Unit(away * std::cos(lift) + tip.Along * (glm::length(away) * std::sin(lift))), stem.Bark ? image(static_cast<float>(a) / sides + wood.Twist * tip.T, along.back() + lift * 0.1f) : glm::vec2(static_cast<float>(a) / sides, tip.Distance + tip.Radius * lift), { random, tip.Radius }, skin.Vertices[rim + a].Color);
					}
					for (int a = 0; a < sides; a++) skin.Indices.insert(skin.Indices.end(), { last + a, last + a + 1, now + a, last + a + 1, now + a + 1, now + a });
					last = now;
				}
				piece.IndexCount = skin.Indices.size() - piece.FirstIndex;
			}
			const std::vector<glm::vec3> foot(rings.front().begin(), rings.front().end() - 1), top(rings.back().begin(), rings.back().end() - 1);
			if ((end == StemEnd::Sawn || end == StemEnd::Broken) && piece.T1 > 0.999f && !wood.OpenTip) Cap(w, stem, top, tip, wood.Hollow > 0.0f ? 0.0f : part.Get(P::Hollow), false, color, random);
			// (a fallen trunk shows its other end too)
			if (root && part.On == 0 && end != StemEnd::Point && stem.At.Direction.y < 0.8f && !wood.OpenFoot) Cap(w, stem, foot, piece.Line.front(), wood.Hollow > 0.0f ? 0.0f : part.Get(P::Hollow), true, rootColor, random);
		}
	}

	namespace {
		// A stem that leaves the crown is shortened (all of its curve alike), one of the great ones that does not get to
		// its edge is drawn out to it. False: nothing of it is left
		bool Trim(const Workshop& w, const glm::vec3& base, std::vector<Piece>& arms, std::vector<Join>& joins) {
			const Crown& crown = w.Envelope;
			const auto out = [&](float factor) {
				for (const Piece& piece : arms) for (const Station& s : piece.Line) {
					const glm::vec3 p = base + (s.Position - base) * factor;
					if (glm::distance(s.Position, base) > 1e-4f && crown.ReachOfWood(p, base.y) > 1.0f) return true;
				}
				return false;
			};
			float factor = 1.0f;
			const float longest = w.Level == 1 ? 1.4f : w.Level == 2 ? 1.15f : 1.0f;
			if (out(1.0f)) {
				float in = 0.0f, outer = 1.0f;
				for (int step = 0; step < 10; step++) { const float mid = (in + outer) * 0.5f; (out(mid) ? outer : in) = mid; }
				factor = in;
				if (factor < 0.25f) return false;
			}
			else if (longest > 1.0f) {
				float in = 1.0f, outer = longest;
				const auto enough = [&](float f) {
					float reach = 0.0f;
					for (const Piece& piece : arms) reach = std::max(reach, crown.ReachOfWood(base + (piece.Line.back().Position - base) * f, base.y));
					return reach > 0.88f || out(f);
				};
				if (!enough(1.0f)) for (int step = 0; step < 8; step++) { const float mid = (in + outer) * 0.5f; (enough(mid) ? outer : in) = mid; }
				factor = in;
			}
			if (factor == 1.0f) return true;
			for (Piece& piece : arms) {
				for (Station& s : piece.Line) { s.Position = base + (s.Position - base) * factor; s.Distance *= factor; }
				piece.Length *= factor;
			}
			for (Join& join : joins) if (join.Radius > 0.0f && glm::distance(join.At, base) > arms.front().Line.front().Radius * 4.0f) join.At = base + (join.At - base) * factor;
			return true;
		}
	}

	void MakeStem(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		const bool child = part.On != 0;
		const Part* host = child ? w.Of.Find(part.On) : nullptr;
		const bool onStem = host && host->Is == Kind::Stem;   // (on the rest, meters)
		Stem stem{ part, site };
		stem.Length = part.Get(P::Length) * (onStem ? site.HostLength : 1.0f) * site.Scale * (site.Dead ? 0.8f : 1.0f);
		stem.Radius = part.Get(P::Radius) * (onStem ? std::min(site.HostRadius, site.HostRadius * std::sqrt(std::max(site.Scale, 0.05f))) : site.Scale);
		if (onStem && part.Get(P::Pipe) > 0.0f) stem.Radius = std::min(stem.Radius, site.HostRadius * site.Share);
		if (site.Dead) stem.Radius *= 0.8f;
		if (stem.Length < 1e-4f || stem.Radius < 1e-5f) return;
		stem.Detail = part.Get(P::Detail) * w.Of.Detail;
		stem.Seed = static_cast<uint32_t>(site.Key >> 7);
		const int ridges = part.Int(P::Ridges);
		stem.Sides = static_cast<int>(std::round((3.0f + 17.0f * std::pow(stem.Radius * w.Of.Size * 2.4f, 0.8f)) * std::sqrt(stem.Detail)));
		if (ridges > 0 || part.Get(P::Lumps) > 0.0f) stem.Sides = std::max(stem.Sides, static_cast<int>(std::min(ridges, 24) * 5 * std::sqrt(stem.Detail)));
		stem.Sides = std::clamp(stem.Sides, 3, 160);
		stem.Bark = FindScan(part.Scan);
		if (stem.Bark && (!stem.Bark->Skin || site.Dead)) stem.Bark = nullptr;   // (dry ones are bare wood)
		if (const float girth = kTau * stem.Radius * w.Of.Size; stem.Bark && !stem.Bark->Relief.empty() && part.Get(P::Relief) > 0.0f && girth > 0.35f) {
			stem.Deep = stem.Bark->Depth * part.Get(P::Relief) * part.Get(P::PatternSize) / w.Of.Size;
			stem.Sides = std::clamp(static_cast<int>(girth * (1.0f + part.Get(P::Flare) * 0.5f) / 0.03f * std::sqrt(stem.Detail)), stem.Sides, 260);
		}
		if (const bool knots = part.Int(P::Knots) > 0, open = IsOpen(part); knots || open || part.Int(P::Splits) > 0 || part.Get(P::Bare) > 0.0f || part.Get(P::Splinters) > 0.0f)
			stem.Sides = std::clamp(static_cast<int>(glm::clamp(kTau * stem.Radius * w.Of.Size / 0.026f, std::min(knots ? 52.0f : 36.0f, kTau * stem.Radius * w.Of.Size / 0.012f), 200.0f) * std::sqrt(stem.Detail)), stem.Sides, 260);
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
		// (a branch on the side of a stem comes out of it)
		if (onStem && part.As<Place>(P::Place) != Place::Tip) { trunk.JoinAt = site.HostAt; trunk.JoinAlong = site.HostAlong; trunk.JoinRadius = site.HostRadius; trunk.JoinLeft = site.HostLeft; }

		std::vector<Piece> grown;
		std::vector<Join> joins;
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
			piece.Dead = site.Dead;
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
					other.JoinAt = g.Now.Position; other.JoinAlong = g.Now.Along; other.JoinRadius = g.Now.Radius * std::sqrt(share); other.JoinLeft = 1e9f;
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
			joins.push_back({ g.JoinAt, g.JoinAlong, g.JoinRadius, g.JoinLeft });
			grown.push_back(std::move(piece));
		}
		if (w.Envelope && w.Level > 0 && !Trim(w, site.Position, grown, joins)) return;
		for (size_t a = 0; a < grown.size(); a++) {
			Skinned(w, stem, grown[a], a == 0, joins[a]);
			pieces.push_back(std::move(grown[a]));
		}
	}

}
