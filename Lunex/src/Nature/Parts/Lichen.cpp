#include "stpch.h"
#include "Lichen.h"
#include "Pieces.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace Lunex::Nature {

	namespace {
		enum Question : uint32_t { Pick = 9000, PickU, PickV, Accept, Big, Spin, Which, Own, Detail = 9100 };

		// ------------------------------------------------------------------ the aggregate, on a flat sheet

		struct Cluster { std::vector<glm::vec2> Points; std::vector<int> Parent; };   // within the unit disc, oldest first

		// Particles of radius 1 are born next to the colony, wander and stick with a chance that likes 2 or 3 neighbours
		Cluster Aggregate(int amount, uint64_t seed) {
			constexpr int kCells = 96;
			constexpr float kCell = 3.2f, kAlpha = 0.01f, kSigma = 3.0f, kTau_ = 2.5f;
			Cluster c;
			std::vector<std::vector<int>> grid(kCells * kCells);
			const auto cellOf = [&](const glm::vec2& p) { return glm::clamp(glm::ivec2(glm::floor(p / kCell)) + kCells / 2, glm::ivec2(1), glm::ivec2(kCells - 2)); };
			const auto add = [&](const glm::vec2& p, int parent) {
				const glm::ivec2 at = cellOf(p);
				grid[at.y * kCells + at.x].push_back(static_cast<int>(c.Points.size()));
				c.Points.push_back(p);
				c.Parent.push_back(parent);
			};
			// The nearest one, and how many are around
			const auto look = [&](const glm::vec2& p, int& nearest, int& around) {
				const glm::ivec2 at = cellOf(p);
				float best = FLT_MAX;
				nearest = -1; around = 0;
				for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) for (int k : grid[(at.y + j) * kCells + at.x + i]) {
					const float d = glm::distance(p, c.Points[k]);
					if (d < kCell) around++;
					if (d < best) { best = d; nearest = k; }
				}
				return best;
			};
			add(glm::vec2(0.0f), 0);
			uint64_t state = seed;
			const auto random = [&] { state = Mix(state, 0x9E37u); return static_cast<float>(state >> 40) / 16777216.0f; };
			const auto way = [&] { const float a = random() * kTau; return glm::vec2(std::cos(a), std::sin(a)); };
			for (int tries = 0; tries < amount * 300 && static_cast<int>(c.Points.size()) < amount; tries++) {
				const int from = std::min(static_cast<int>(random() * c.Points.size()), static_cast<int>(c.Points.size()) - 1);
				glm::vec2 p = c.Points[from] + way() * 2.05f;
				for (int step = 0; step < 12; step++) {
					int nearest, around;
					const float d = look(p, nearest, around);
					if (d > 6.0f) break;   // (it got lost)
					if (d >= 1.9f && d < 2.5f) {
						const float n = static_cast<float>(around), likes = kAlpha + (1.0f - kAlpha) * std::exp(-kSigma * (n - kTau_) * (n - kTau_));
						if (random() < likes) { add(p, nearest); break; }
					}
					const glm::vec2 next = p + way();
					int other, there;
					if (look(next, other, there) >= 1.9f) p = next;
				}
			}
			float far_ = 1.0f;
			for (const glm::vec2& p : c.Points) far_ = std::max(far_, glm::length(p));
			for (glm::vec2& p : c.Points) p /= far_;
			return c;
		}

		// Once for each form and seed: every colony of every plant takes one of these, turned
		std::shared_ptr<const Cluster> ClusterOf(LichenForm form, int variant) {
			constexpr int kAmount[] = { 500, 700, 220 };
			static std::mutex lock;
			static std::unordered_map<int, std::shared_ptr<const Cluster>> grown;
			const int key = static_cast<int>(form) * 64 + variant;
			const std::scoped_lock held(lock);
			std::shared_ptr<const Cluster>& c = grown[key];
			if (!c) c = std::make_shared<Cluster>(Aggregate(kAmount[static_cast<int>(form)], Mix(0x11C4E7, key)));
			return c;
		}

		// Points of the aggregate at least `apart` from each other, oldest first
		std::vector<int> Spread(const Cluster& c, float apart) {
			std::vector<int> kept;
			for (int i = 0; i < static_cast<int>(c.Points.size()); i++)
				if (std::none_of(kept.begin(), kept.end(), [&](int k) { return glm::distance(c.Points[k], c.Points[i]) < apart; })) kept.push_back(i);
			return kept;
		}

		// ------------------------------------------------------------------ what carries them

		struct Face { glm::vec3 P[3], N[3]; glm::vec4 Color[3]; glm::vec3 Normal; float Area, Radius; };

		uint64_t CellKey(const glm::ivec3& c) { return Mix(Mix(static_cast<uint32_t>(c.x), static_cast<uint32_t>(c.y)), static_cast<uint32_t>(c.z)); }

		struct Carrier {
			std::vector<Face> Faces;
			std::vector<float> Upto;   // area up to each one
			std::unordered_map<uint64_t, std::vector<int>> Grid;
			std::vector<uint32_t> Seen;
			uint32_t Stamp = 0;
			float Cell = 0.1f;

			void Gather(const Workshop& w, const std::vector<const Piece*>& pieces) {
				float area = 0.0f;
				for (const Piece* piece : pieces) {
					const Surface& s = w.Out.Surfaces[piece->Surface];
					const bool stem = piece->Of->Is == Kind::Stem, plant = piece->Of->Is != Kind::Rock && piece->Of->Is != Kind::Model;
					for (size_t i = piece->FirstIndex; i + 2 < piece->FirstIndex + piece->IndexCount; i += 3) {
						Face f;
						f.Radius = 0.0f;
						for (int k = 0; k < 3; k++) {
							const Vertex& v = s.Vertices[s.Indices[i + k]];
							f.P[k] = v.Position; f.N[k] = v.Normal;
							// (the colors of a rock say something else: only its light, and it does not sway)
							f.Color[k] = plant ? v.Color : glm::vec4(0.0f, 0.0f, 0.0f, v.Color.a);
							f.Radius += stem ? v.TexCoords1.y / 3.0f : 1000.0f;
						}
						const glm::vec3 n = glm::cross(f.P[1] - f.P[0], f.P[2] - f.P[0]);
						const float l = glm::length(n);
						if (l < 1e-12f || (piece->Of->On == 0 && std::max({ f.P[0].y, f.P[1].y, f.P[2].y }) < 0.0f)) continue;
						f.Normal = n / l;
						f.Area = l * 0.5f;
						area += f.Area;
						Faces.push_back(f);
						Upto.push_back(area);
					}
				}
			}
			float Area() const { return Upto.empty() ? 0.0f : Upto.back(); }

			void Index(float reach) {
				Cell = std::max(reach * 3.0f, std::sqrt(2.0f * Area() / std::max<size_t>(Faces.size(), 1)) * 1.5f);
				for (int i = 0; i < static_cast<int>(Faces.size()); i++) {
					const Face& f = Faces[i];
					const glm::ivec3 low(glm::floor(glm::min(f.P[0], glm::min(f.P[1], f.P[2])) / Cell)), high(glm::floor(glm::max(f.P[0], glm::max(f.P[1], f.P[2])) / Cell));
					for (int z = low.z; z <= high.z; z++) for (int y = low.y; y <= high.y; y++) for (int x = low.x; x <= high.x; x++) Grid[CellKey({ x, y, z })].push_back(i);
				}
				Seen.assign(Faces.size(), 0);
			}
			std::vector<const Face*> Near(const glm::vec3& at, float reach) {
				std::vector<const Face*> found;
				Stamp++;
				const glm::ivec3 low(glm::floor((at - reach) / Cell)), high(glm::floor((at + reach) / Cell));
				for (int z = low.z; z <= high.z; z++) for (int y = low.y; y <= high.y; y++) for (int x = low.x; x <= high.x; x++) {
					const auto cell = Grid.find(CellKey({ x, y, z }));
					if (cell == Grid.end()) continue;
					for (int i : cell->second) if (Seen[i] != Stamp) { Seen[i] = Stamp; found.push_back(&Faces[i]); }
				}
				return found;
			}
		};

		// A point of the surface, with what it has there
		struct Spot { glm::vec3 At, Normal; glm::vec4 Color; };

		Spot SpotOf(const Face& f, float u, float v) {
			const float w = 1.0f - u - v;
			return { f.P[0] * w + f.P[1] * u + f.P[2] * v, Unit(f.N[0] * w + f.N[1] * u + f.N[2] * v, f.Normal), f.Color[0] * w + f.Color[1] * u + f.Color[2] * v };
		}

		// The nearest point of a triangle, as shares of its corners (Ericson, Real-Time Collision Detection)
		glm::vec2 Closest(const Face& f, const glm::vec3& p) {
			const glm::vec3 ab = f.P[1] - f.P[0], ac = f.P[2] - f.P[0], ap = p - f.P[0];
			const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
			if (d1 <= 0.0f && d2 <= 0.0f) return { 0.0f, 0.0f };
			const glm::vec3 bp = p - f.P[1];
			const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
			if (d3 >= 0.0f && d4 <= d3) return { 1.0f, 0.0f };
			const float vc = d1 * d4 - d3 * d2;
			if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return { d1 / (d1 - d3), 0.0f };
			const glm::vec3 cp = p - f.P[2];
			const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
			if (d6 >= 0.0f && d5 <= d6) return { 0.0f, 1.0f };
			const float vb = d5 * d2 - d1 * d6;
			if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return { 0.0f, d2 / (d2 - d6) };
			const float va = d3 * d6 - d5 * d4;
			if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) { const float t = (d4 - d3) / ((d4 - d3) + (d5 - d6)); return { 1.0f - t, t }; }
			const float sum = 1.0f / (va + vb + vc);
			return { vb * sum, vc * sum };
		}

		// The flat sheet of one colony, laid on the triangles around it
		struct Ground {
			std::vector<const Face*> Faces;
			glm::vec3 Center, Normal, T, B;
			float Radius;

			// Straight down onto the surface; where that misses (it went round a branch), the nearest point
			Spot Lay(const glm::vec2& flat) const {
				const glm::vec3 from = Center + T * flat.x + B * flat.y;
				const Face* hit = nullptr;
				glm::vec2 share(0.0f);
				float best = Radius * 1.2f;
				for (const Face* f : Faces) {
					if (glm::dot(f->Normal, Normal) < 0.2f) continue;
					const glm::vec3 e1 = f->P[1] - f->P[0], e2 = f->P[2] - f->P[0], p = glm::cross(Normal, e2);
					const float det = glm::dot(e1, p);
					if (std::abs(det) < 1e-14f) continue;
					const glm::vec3 s = from - f->P[0], q = glm::cross(s, e1);
					const float u = glm::dot(s, p) / det, v = glm::dot(Normal, q) / det, along = std::abs(glm::dot(e2, q) / det);
					if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && along < best) { best = along; hit = f; share = { u, v }; }
				}
				if (!hit) {
					float nearest = FLT_MAX;
					for (const Face* f : Faces) {
						const glm::vec2 s = Closest(*f, from);
						const float d = glm::distance(from, f->P[0] + (f->P[1] - f->P[0]) * s.x + (f->P[2] - f->P[0]) * s.y);
						if (d < nearest) { nearest = d; hit = f; share = s; }
					}
				}
				return hit ? SpotOf(*hit, share.x, share.y) : Spot{ from, Normal, glm::vec4(0, 0, 0, 1) };
			}
		};

		// ------------------------------------------------------------------ the shapes

		// What the shader reads in uv.x (lnx_nature_lichen): which face of the lichen it is
		enum Zone { Top = 0, Under = 1, Cup = 2, Crust = 3 };

		struct Colony {
			Surface& Out;
			const Ground& Sheet;
			float Random;                          // of the colony
			glm::mat2 Turn;

			std::vector<glm::vec2> Flat;           // where each of its vertices is on the sheet
			uint32_t First = static_cast<uint32_t>(Out.Vertices.size());

			uint32_t Put(const glm::vec3& at, const glm::vec3& normal, const glm::vec4& color, const glm::vec2& flat, int zone, float out, float flutter = 0.0f) {
				Flat.push_back(flat);
				return AddVertex(Out, at, normal, { zone * 2.0f + 0.5f, out }, { Random, out }, { color.r, color.g, flutter, color.a });
			}
			// `flat`: in the unit disc of the colony; `height`: meters over the surface
			uint32_t Point(const glm::vec2& flat, float height, int zone, float out) {
				const glm::vec2 on = Turn * flat * Sheet.Radius;
				const Spot s = Sheet.Lay(on);
				return Put(s.At + s.Normal * height, s.Normal, s.Color, on, zone, out);
			}
			// Facing away from the surface (`up`) or towards it
			void Triangle(uint32_t a, uint32_t b, uint32_t c, bool up = true) {
				const glm::vec2 x = Flat[b - First] - Flat[a - First], y = Flat[c - First] - Flat[a - First];
				if ((x.x * y.y - x.y * y.x > 0.0f) != up) std::swap(b, c);
				Out.Indices.insert(Out.Indices.end(), { a, b, c });
			}
		};

		// A little cup or disc: its wall, its rim and its middle
		void Disc(Colony& c, const glm::vec2& at, float radius, float base, float rise, int sides) {
			const uint32_t middle = c.Point(at, base + rise * 0.6f, Cup, 0.5f);
			std::vector<uint32_t> foot(sides), rim(sides);
			for (int i = 0; i < sides; i++) {
				const glm::vec2 way(std::cos(kTau * i / sides), std::sin(kTau * i / sides));
				foot[i] = c.Point(at + way * radius, base, Top, 0.6f);
				rim[i] = c.Point(at + way * (radius * 0.8f), base + rise, Top, 0.9f);
			}
			for (int i = 0; i < sides; i++) {
				const int j = (i + 1) % sides;
				c.Triangle(foot[i], foot[j], rim[j]); c.Triangle(foot[i], rim[j], rim[i]);
				c.Triangle(middle, rim[i], rim[j]);
			}
		}

		// Leafy lobes around one point, in two layers, each with a round end and a raised rim; the old middle is a wrinkled cushion
		void Rosette(Colony& c, const Cluster& cluster, const Part& part, uint64_t key, float detail) {
			const float radius = c.Sheet.Radius, relief = part.Get(P::Relief) * glm::clamp(radius / 0.04f, 0.5f, 1.3f);
			// (where its aggregate went further, its lobes do too: no two are the same circle)
			constexpr int kSectors = 16;
			float reach[kSectors];
			std::fill(reach, reach + kSectors, 0.3f);
			const auto sectorOf = [](float angle) { return static_cast<int>(glm::fract(angle / kTau) * kSectors) % kSectors; };
			for (const glm::vec2& p : cluster.Points) {
				const int s = sectorOf(std::atan2(p.y, p.x));
				reach[s] = std::max(reach[s], glm::length(p));
			}
			const int outer = std::clamp(static_cast<int>(std::round((6.0f + radius * 110.0f) * std::sqrt(glm::clamp(detail, 0.2f, 2.5f)))), 6, 16);
			const float spin = Chance(key, Detail + 1) * kTau;
			for (int layer = 0, made = 0; layer < 2; layer++) {
				const int lobes = layer == 0 ? outer : std::max(4, outer * 2 / 3);
				for (int i = 0; i < lobes; i++, made++) {
					const uint64_t own = Mix(key, Detail + 100 + made);
					const float angle = spin + (i + layer * 0.5f + Either(own, 1) * 0.3f) * kTau / lobes;
					const glm::vec2 d(std::cos(angle), std::sin(angle)), across(-d.y, d.x);
					const float end = layer == 0 ? glm::mix(0.72f, 1.05f, glm::clamp(reach[sectorOf(angle)], 0.0f, 1.0f)) + Either(own, 2) * 0.2f : 0.55f + Either(own, 3) * 0.18f;
					const float begin = layer == 0 ? 0.25f : 0.08f, wide = end * kPi / lobes * 0.98f * (1.0f + Either(own, 4) * 0.22f);
					// (heights: one lobe over the next, the inner ones over the outer)
					const float low = 0.0004f + (layer * 0.0012f + (i % 3) * 0.00035f) * relief, lift = (0.0012f + 0.0022f * Chance(own, 5)) * relief * (layer ? 0.8f : 1.0f);
					const bool notch = Chance(own, 6) < 0.4f;
					constexpr float kAlong[] = { 0.0f, 0.45f, 0.8f, 0.97f }, kWide[] = { 0.35f, 0.75f, 1.12f, 0.66f };
					uint32_t v[4][3];
					glm::vec2 tips[3];
					for (int row = 0; row < 4; row++) for (int col = 0; col < 3; col++) {
						const float x = static_cast<float>(col - 1);
						float t = kAlong[row];
						if (row == 3 && col == 1) t = notch ? 0.9f : 1.07f;
						const glm::vec2 p = d * glm::mix(begin, end, t) + across * (x * wide * kWide[row]);
						const bool rim = row == 3 || (col != 1 && row > 0);
						const float h = low + lift * t * t + (rim ? 0.0007f * relief * t : 0.0f) + 0.0004f * relief * Either(own, 10 + row * 3 + col);
						v[row][col] = c.Point(p, std::max(h, 0.0003f), Top, rim ? 0.72f + 0.28f * t : 0.35f * t + 0.3f * Chance(own, 7));
						if (row == 3) tips[col] = p;
					}
					for (int row = 0; row < 3; row++) for (int col = 0; col < 2; col++) {
						c.Triangle(v[row][col], v[row][col + 1], v[row + 1][col + 1]);
						c.Triangle(v[row][col], v[row + 1][col + 1], v[row + 1][col]);
					}
					// Under its raised end, in the dark
					uint32_t edge[3], under[3];
					for (int col = 0; col < 3; col++) {
						edge[col] = c.Point(tips[col], low + lift, Under, 1.0f);
						under[col] = c.Point(tips[col] - d * ((end - begin) * 0.14f), low * 0.5f, Under, 0.9f);
					}
					for (int col = 0; col < 2; col++) { c.Triangle(edge[col], edge[col + 1], under[col + 1], false); c.Triangle(edge[col], under[col + 1], under[col], false); }
				}
			}
			// The middle: small folds
			constexpr int kAround = 8;
			const float base = 0.0028f * relief;
			const uint32_t middle = c.Point(glm::vec2(0.0f), base, Top, 0.1f);
			uint32_t last[kAround], now[kAround];
			for (int ring = 1; ring <= 2; ring++) {
				for (int i = 0; i < kAround; i++) {
					const uint64_t own = Mix(key, Detail + 900 + ring * 16 + i);
					const float a = spin + (i + ring * 0.5f + Either(own, 1) * 0.35f) * kTau / kAround, r = ring * 0.19f * (1.0f + Either(own, 2) * 0.3f);
					const float h = ring == 2 ? 0.0015f * relief : base + Either(own, 3) * 0.0018f * relief;
					now[i] = c.Point(glm::vec2(std::cos(a), std::sin(a)) * r, std::max(h, 0.0005f), Top, i & 1 ? 0.75f : 0.2f);
				}
				for (int i = 0; i < kAround; i++) {
					const int j = (i + 1) % kAround;
					if (ring == 1) c.Triangle(middle, now[i], now[j]);
					else { c.Triangle(last[i], now[i], now[j]); c.Triangle(last[i], now[j], last[j]); }
				}
				std::copy(now, now + kAround, last);
			}
			const int cups = static_cast<int>(std::round(part.Get(P::Cups) * 12.0f * std::min(radius / 0.04f, 1.0f)));
			for (int k = 0; k < cups; k++) {
				const float a = Chance(key, Detail + 2100 + k) * kTau, r = 0.5f * std::sqrt(Chance(key, Detail + 2200 + k));
				Disc(c, glm::vec2(std::cos(a), std::sin(a)) * r, 0.07f + 0.05f * Chance(key, Detail + 2300 + k), 0.003f * relief, 0.0013f * relief, 6);
			}
		}

		// A thin patch half a millimeter over what it covers; its cracks are drawn by the shader, its discs are small domes
		void Patch(Colony& c, const Cluster& cluster, const Part& part, uint64_t key, float detail) {
			const int sectors = std::clamp(static_cast<int>(18.0f * std::sqrt(detail)), 9, 32), rings = 3;
			std::vector<float> reach(sectors, 0.3f), soft(sectors);
			for (const glm::vec2& p : cluster.Points) {
				const int s = static_cast<int>((std::atan2(p.y, p.x) / kTau + 0.5f) * sectors) % sectors;
				reach[s] = std::max(reach[s], glm::length(p));
			}
			for (int s = 0; s < sectors; s++) soft[s] = (reach[(s + sectors - 1) % sectors] + reach[s] * 2.0f + reach[(s + 1) % sectors]) * 0.25f;
			const uint32_t middle = c.Point(glm::vec2(0.0f), 0.0008f, Crust, 0.0f);
			std::vector<uint32_t> last(sectors, middle), now(sectors);
			for (int r = 1; r <= rings; r++) {
				const float out = static_cast<float>(r) / rings;
				for (int s = 0; s < sectors; s++) {
					const float a = (s + 0.5f) / sectors * kTau - kPi;
					const float h = r == rings ? 0.0002f : 0.0005f + 0.0003f * part.Get(P::Relief) * Chance(key, Detail + r * 64 + s);
					now[s] = c.Point(glm::vec2(std::cos(a), std::sin(a)) * (soft[s] * out), h, Crust, out);
				}
				for (int s = 0; s < sectors; s++) {
					const int t = (s + 1) % sectors;
					if (r == 1) c.Triangle(middle, now[s], now[t]);
					else { c.Triangle(last[s], now[s], now[t]); c.Triangle(last[s], now[t], last[t]); }
				}
				last = now;
			}
			const std::vector<int> places = Spread(cluster, 0.22f);
			const int discs = static_cast<int>(std::round(part.Get(P::Cups) * 14.0f));
			for (int k = 0, made = 0; k < static_cast<int>(places.size()) && made < discs; k++) {
				const glm::vec2 at = cluster.Points[places[k]];
				if (glm::length(at) > 0.55f) continue;
				Disc(c, at, 0.045f + 0.05f * Chance(key, Detail + 2100 + k), 0.0009f, 0.0008f * part.Get(P::Relief), 5);
				made++;
			}
		}

		// Straps from one point that fork, curl and give way to their weight. `length`: of the longest, meters
		void Tuft(Colony& c, const Cluster& cluster, const Part& part, uint64_t key, float detail, float length) {
			const std::vector<int> straps = Spread(cluster, 0.34f / std::sqrt(glm::clamp(detail, 0.3f, 2.5f)));
			const int steps = std::clamp(static_cast<int>(5.0f * std::sqrt(detail)), 3, 8);
			const glm::vec3 down(0, -1, 0);
			for (size_t n = 0; n < straps.size(); n++) {
				const glm::vec2 flat = c.Turn * cluster.Points[straps[n]];
				const Spot foot = c.Sheet.Lay(flat * (c.Sheet.Radius * 0.2f));
				const glm::vec3 out = Unit(foot.Normal * 0.7f + c.Sheet.T * flat.x + c.Sheet.B * flat.y + down * 0.2f, foot.Normal);
				const float mine = length * (0.55f + 0.45f * Chance(key, Detail + n)), width = glm::clamp(length * 0.07f, 0.001f, 0.005f) * (0.7f + 0.6f * Chance(key, Detail + 100 + n));
				// (one strap, and the arm that leaves it in the middle)
				const auto strap = [&](glm::vec3 p, glm::vec3 d, int count, float step, float wide, float from, uint64_t own) {
					glm::vec3 side = Across(d);
					side = Turned(side, d, Chance(own, Spin) * kTau);
					uint32_t last[2]{};
					for (int i = 0; i <= count; i++) {
						const float t = from + (1.0f - from) * i / count, half = wide * 0.5f * (1.0f - 0.65f * t);
						uint32_t now[2];
						for (int k = 0; k < 2; k++) now[k] = c.Put(p + side * (k ? half : -half), foot.Normal, foot.Color, flat, Top, t, 0.005f * t * t);
						if (i > 0) { c.Out.Indices.insert(c.Out.Indices.end(), { last[0], last[1], now[1], last[0], now[1], now[0] }); }
						last[0] = now[0]; last[1] = now[1];
						d = Unit(Turned(d + down * (0.45f / count * 2.0f), side, Either(own, Own) * 1.6f / count), d);
						side = Unit(side - d * glm::dot(side, d), Across(d));
						p += d * step;
					}
				};
				const uint64_t own = Mix(key, n);
				strap(foot.At + foot.Normal * 0.001f, out, steps, mine / steps, width, 0.0f, own);
				const int fork = steps / 2;
				const glm::vec3 turned = Unit(Turned(out, Across(out), Either(own, Which) * 0.9f) + down * 0.4f, out);
				strap(foot.At + foot.Normal * 0.001f + out * (mine / steps * fork), turned, steps - fork, mine / steps * 0.9f, width * 0.7f, 0.45f, Mix(own, 1));
			}
		}

		// The normals of what was added, from its triangles
		void Normals(Surface& s, uint32_t firstVertex, size_t firstIndex) {
			std::vector<glm::vec3> sum(s.Vertices.size() - firstVertex, glm::vec3(0.0f));
			for (size_t i = firstIndex; i + 2 < s.Indices.size(); i += 3) {
				const uint32_t* of = s.Indices.data() + i;
				const glm::vec3 n = glm::cross(s.Vertices[of[1]].Position - s.Vertices[of[0]].Position, s.Vertices[of[2]].Position - s.Vertices[of[0]].Position);
				for (int k = 0; k < 3; k++) sum[of[k] - firstVertex] += n;
			}
			for (size_t i = 0; i < sum.size(); i++) s.Vertices[firstVertex + i].Normal = Unit(sum[i], s.Vertices[firstVertex + i].Normal);
		}

		// What a colony is from far: a hexagon that covers what it does
		struct FarColony { glm::vec3 At, Normal, T, B; glm::vec4 Color; float Radius, Area, Random, Chance; int Zone; };

		void FromFar(Surface& s, const std::vector<FarColony>& colonies, float usual) {
			s.Near = s.Vertices.size();
			if (colonies.size() < 30) return;
			struct Level { float Kept, Error; };   // Error: of the radius of a colony
			for (const Level& level : { Level{ 1.0f, 0.4f }, Level{ 0.5f, 1.0f }, Level{ 0.2f, 2.5f } }) {
				const uint32_t first = static_cast<uint32_t>(s.Far.Indices.size());
				for (const FarColony& c : colonies) {
					if (c.Chance >= level.Kept) continue;
					// (the area of a hexagon is 2.598 r^2)
					const float r = std::sqrt(c.Area / level.Kept / 2.598f);
					const auto add = [&](const glm::vec2& p) { return AddVertex(s, c.At + c.T * p.x + c.B * p.y, c.Normal, { c.Zone * 2.0f + 0.5f, 0.5f }, { c.Random, 0.5f }, { c.Color.r, c.Color.g, 0.0f, c.Color.a }); };
					const uint32_t middle = add(glm::vec2(0.0f));
					uint32_t rim[6];
					for (int i = 0; i < 6; i++) rim[i] = add(glm::vec2(std::cos(i * kTau / 6.0f), std::sin(i * kTau / 6.0f)) * r);
					for (int i = 0; i < 6; i++) s.Far.Indices.insert(s.Far.Indices.end(), { middle, rim[i], rim[(i + 1) % 6] });
				}
				const uint32_t count = static_cast<uint32_t>(s.Far.Indices.size()) - first;
				if (count > 0) s.Far.Levels.push_back({ first, count, usual * level.Error });
			}
		}

		// How much the place suits it: more on the upper side and the chosen compass side, less near the ground or underneath
		float Suits(const Part& part, const glm::vec3& normal, float height) {
			const float upper = glm::mix(1.0f, 0.05f + 0.95f * Smooth(-0.3f, 0.9f, normal.y), part.Get(P::UpperSide));
			const float way = glm::radians(part.Get(P::CompassWay));
			const float side = glm::mix(1.0f, 0.05f + 0.95f * Smooth(-0.4f, 0.9f, normal.x * std::cos(way) + normal.z * std::sin(way)), part.Get(P::Compass));
			const float lowest = part.Get(P::Lowest), low = Smooth(lowest * 0.8f, lowest * 1.2f + 0.1f, height);
			return upper * side * low * glm::mix(0.25f, 1.0f, Smooth(-0.85f, -0.2f, normal.y));
		}
	}

	void MakeLichens(Workshop& w, const Part& part, const std::vector<const Piece*>& carriers) {
		Carrier on;
		on.Gather(w, carriers);
		if (on.Faces.empty()) return;
		const LichenForm form = part.As<LichenForm>(P::LichenForm);
		const float size = std::max(w.Of.Size, 1e-3f), half = part.Get(P::Across) * 0.5f / size, vary = part.Get(P::SizeVary), detail = part.Get(P::Detail) * w.Of.Detail;
		const float largest = half * (1.0f + vary);
		on.Index(largest);

		// The plant pays for its lichens with a share of its triangles
		size_t plant = 0;
		for (const Surface& s : w.Out.Surfaces) {
			const Part* of = w.Of.Find(s.Part);
			if (of && of->Is != Kind::Lichen) plant += s.Indices.size() / 3;
		}
		const size_t budget = std::max<size_t>(20'000, plant / 4);

		// The colonies that are there already, its own and of other lichens
		std::unordered_map<uint64_t, std::vector<size_t>> taken;
		float cell = std::max(largest * 2.0f, 1e-3f);
		for (const LichenColony& c : w.Out.Colonies) cell = std::max(cell, c.Radius * 2.0f);
		const auto cellOf = [&](const glm::vec3& p) { return glm::ivec3(glm::floor(p / cell)); };
		for (size_t i = 0; i < w.Out.Colonies.size(); i++) taken[CellKey(cellOf(w.Out.Colonies[i].At))].push_back(i);
		const auto inside = [&](const glm::vec3& p, float radius) {
			const glm::ivec3 at = cellOf(p);
			for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
				const auto found = taken.find(CellKey(at + glm::ivec3(x, y, z)));
				if (found == taken.end()) continue;
				for (size_t i : found->second) if (glm::distance(p, w.Out.Colonies[i].At) < std::max(radius, w.Out.Colonies[i].Radius) * 0.6f) return true;
			}
			return false;
		};

		const size_t index = w.SurfaceOf(part, Skin::Outside);
		const uint64_t seed = Mix(Mix(w.Of.Seed, 0x11C4E), Mix(part.Id, static_cast<uint64_t>(part.Int(P::Shuffle))));
		const int wanted = static_cast<int>(std::min(part.Get(P::Colonies) * on.Area() * size * size, 20'000.0f));
		std::vector<FarColony> colonies;
		const size_t start = w.Out.Surfaces[index].Indices.size();
		for (int tries = 0, made = 0; tries < wanted * 4 && made < wanted; tries++) {
			if ((w.Out.Surfaces[index].Indices.size() - start) / 3 >= budget || ((tries & 127) == 0 && w.Enough())) break;
			const uint64_t key = Mix(seed, tries);
			const size_t f = std::min<size_t>(std::lower_bound(on.Upto.begin(), on.Upto.end(), Chance(key, Pick) * on.Area()) - on.Upto.begin(), on.Faces.size() - 1);
			const Face& face = on.Faces[f];
			float u = Chance(key, PickU), v = Chance(key, PickV);
			if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
			const Spot spot = SpotOf(face, u, v);
			const float suits = Suits(part, spot.Normal, spot.At.y * size);
			if (Chance(key, Accept) >= suits) continue;
			// (many small ones and a few large: squared)
			const float age = Chance(key, Big);
			float radius = half * std::max(0.25f, 1.0f - vary + 2.0f * vary * age * age) * glm::mix(0.6f, 1.0f, suits);
			// (on a thin stem only a small one holds, and a twig has none)
			if (form != LichenForm::Tuft) radius = std::min(radius, face.Radius * 1.6f);
			if (radius < half * 0.25f || face.Radius < 0.006f / size || inside(spot.At, radius)) continue;

			Ground ground;
			ground.Center = spot.At;
			ground.Normal = spot.Normal;
			ground.T = Across(spot.Normal);
			ground.B = glm::cross(spot.Normal, ground.T);
			ground.Radius = radius;
			ground.Faces = on.Near(spot.At, radius * 1.5f);

			const int variant = std::min(static_cast<int>(Chance(key, Which) * 6.0f), 5);
			const std::shared_ptr<const Cluster> cluster = ClusterOf(form, variant);
			const float angle = Chance(key, Spin) * kTau;
			Surface& s = w.Out.Surfaces[index];
			const uint32_t firstVertex = static_cast<uint32_t>(s.Vertices.size());
			const size_t firstIndex = s.Indices.size();
			Colony colony{ s, ground, Chance(key, Own), glm::mat2(std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle)) };
			if (form == LichenForm::Rosette) Rosette(colony, *cluster, part, key, detail);
			else if (form == LichenForm::Crust) Patch(colony, *cluster, part, key, detail);
			else Tuft(colony, *cluster, part, key, detail, radius * 2.0f);
			Normals(s, firstVertex, firstIndex);
			// (the ones that overlap are not at one height: they would flicker)
			if (form != LichenForm::Tuft) {
				const float over = Chance(key, Big + 7) * 0.0016f;
				for (size_t i = firstVertex; i < s.Vertices.size(); i++) s.Vertices[i].Position += ground.Normal * over;
			}

			float area = 0.0f;
			for (size_t i = firstIndex; i + 2 < s.Indices.size(); i += 3)
				area += 0.5f * glm::length(glm::cross(s.Vertices[s.Indices[i + 1]].Position - s.Vertices[s.Indices[i]].Position, s.Vertices[s.Indices[i + 2]].Position - s.Vertices[s.Indices[i]].Position));
			FarColony seen{ spot.At + spot.Normal * 0.001f, spot.Normal, ground.T, ground.B, spot.Color, radius, area, colony.Random, Chance(key, Accept + 50), form == LichenForm::Crust ? Crust : Top };
			if (form == LichenForm::Tuft) {   // (what hangs is seen from the side)
				seen.B = Unit(glm::vec3(0, -1, 0) + spot.Normal * 0.4f);
				seen.T = Across(seen.B);
				seen.Normal = Unit(glm::cross(seen.T, seen.B), spot.Normal);
				seen.At = spot.At + seen.B * radius;
			}
			colonies.push_back(seen);
			taken[CellKey(cellOf(spot.At))].push_back(w.Out.Colonies.size());
			w.Out.Colonies.push_back({ part.Id, spot.At, radius });
			made++;
		}
		FromFar(w.Out.Surfaces[index], colonies, half);
	}

}
