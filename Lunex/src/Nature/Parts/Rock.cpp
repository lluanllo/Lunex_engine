#include "stpch.h"
#include "Pieces.h"
#include "Nature/Scan.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

// Rocks: how far a point is from the stone (a field made of cuts, layers, cracks, holes and veins), and a mesh of where it is 0.
// The mesh is made as in surface nets, one point per cell; then each point goes to where the planes of the ones around it
// meet, so the edges of the cuts stay sharp

namespace Lunex::Nature {

	namespace {
		float SmoothMax(float a, float b, float k) {
			if (k <= 0.0f) return std::max(a, b);
			const float h = std::max(k - std::abs(a - b), 0.0f) / k;
			return std::max(a, b) + h * h * k * 0.25f;
		}

		// Half of the way to the wall between two cells of chance, in cells
		float ToWall(const glm::vec3& p, uint32_t seed) {
			const glm::vec3 cell = glm::floor(p), f = p - cell;
			const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y), z = static_cast<int>(cell.z);
			glm::vec3 sites[27], nearest(0.0f);
			float best = FLT_MAX;
			int n = 0;
			for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
				const glm::vec3 r = glm::vec3(i, j, k) + glm::vec3(LatticeValue(x + i, y + j, z + k, seed), LatticeValue(x + i, y + j, z + k, seed + 1u), LatticeValue(x + i, y + j, z + k, seed + 2u)) - f;
				sites[n++] = r;
				if (const float d = glm::dot(r, r); d < best) { best = d; nearest = r; }
			}
			float wall = FLT_MAX;
			for (const glm::vec3& r : sites) {
				const glm::vec3 between = r - nearest;
				const float l = glm::dot(between, between);
				if (l > 1e-6f) wall = std::min(wall, glm::dot(0.5f * (nearest + r), between) / std::sqrt(l));
			}
			return std::max(wall, 0.0f);
		}

		// A stone that breaks in blocks: each cell of chance came off a little more or a little less. 0..1, steep where two meet
		float Ledges(const glm::vec3& p, uint32_t seed) {
			const glm::vec3 cell = glm::floor(p), f = p - cell;
			const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y), z = static_cast<int>(cell.z);
			float a = FLT_MAX, b = FLT_MAX, of = 0.0f, other = 0.0f;
			for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
				const glm::vec3 r = glm::vec3(i, j, k) + glm::vec3(LatticeValue(x + i, y + j, z + k, seed), LatticeValue(x + i, y + j, z + k, seed + 1u), LatticeValue(x + i, y + j, z + k, seed + 2u)) - f;
				const float d = glm::length(r), v = LatticeValue(x + i, y + j, z + k, seed + 3u);
				if (d < a) { b = a; other = of; a = d; of = v; } else if (d < b) { b = d; other = v; }
			}
			return glm::mix((of + other) * 0.5f, of, Smooth(0.0f, 0.09f, b - a));
		}

		struct Field {
			const Part& Of;
			glm::vec3 Half;
			float Size;                        // a rock of this size in every direction has its volume
			uint32_t Seed;
			struct Cut { glm::vec3 Normal; float Distance; };
			std::vector<Cut> Cuts;
			struct Column { glm::vec2 At; float Top; };
			std::vector<Column> Columns;
			struct Mass { glm::vec3 Middle; glm::mat3 Turn; float Size; };   // the stones that grew into one
			std::vector<Mass> Masses;
			glm::mat3 Joints;                  // the directions it breaks along
			RockForm Form;
			float Soft, Warp, Rough, RoughScale;
			float Cell = 0.0f;                 // of the grid it is asked on: nothing thinner than that
			glm::vec3 Bed;                     // up, across the layers

			Field(const Part& part, uint64_t key) : Of(part) {
				Half = glm::max(glm::vec3(part.Get(P::Width), part.Get(P::Length), part.Get(P::Depth)) * 0.5f, glm::vec3(0.002f));
				Size = 2.0f * std::cbrt(Half.x * Half.y * Half.z);
				Seed = static_cast<uint32_t>(key >> 11);
				Form = part.As<RockForm>(P::RockForm);
				const float edge = part.Get(P::Edge);
				Soft = Size * (Form == RockForm::Pebble ? 0.25f + 0.5f * edge : 0.35f * edge * edge + 0.004f);
				Rough = part.Get(P::Rough);
				RoughScale = 1.0f / (Size * part.Get(P::RoughSize));
				Warp = Size * 0.10f * std::min(1.0f, Rough * 1.6f) * (Form == RockForm::Pebble ? 0.4f : 1.0f);
				const float tilt = glm::radians(part.Get(P::Tilt)), around = Chance(key, 7001) * kTau;
				Bed = glm::vec3(std::sin(tilt) * std::cos(around), std::cos(tilt), std::sin(tilt) * std::sin(around));
				// The cuts look everywhere, none two the same way
				const int cuts = part.Int(P::Cuts);
				for (int i = 0; i < cuts; i++) {
					const float y = 1.0f - 2.0f * (i + 0.5f) / cuts, r = std::sqrt(std::max(0.0f, 1.0f - y * y)), a = i * 2.39996f + around;
					const glm::vec3 n = Unit(glm::vec3(r * std::cos(a), y, r * std::sin(a)) + 0.55f * glm::vec3(Either(key, 7100 + i), Either(key, 7200 + i), Either(key, 7300 + i)));
					const float reach = Form == RockForm::Slab || Form == RockForm::Cliff ? glm::dot(glm::abs(n), Half) : glm::length(n * Half);   // to the skin, that way
					const float deep = Form == RockForm::Shard ? 0.12f + 0.42f * Chance(key, 7400 + i) : Form == RockForm::Cliff ? 0.02f + 0.16f * Chance(key, 7400 + i) : 0.03f + 0.25f * Chance(key, 7400 + i);
					if (Form == RockForm::Cliff && n.z < -0.3f) continue;
					Cuts.push_back({ n, reach * (1.0f - deep) });
				}
				const glm::vec3 across = Across(Bed);
				Joints = glm::transpose(glm::mat3(Turned(across, Bed, around * 3.0f), Bed, Turned(glm::cross(across, Bed), Bed, around * 3.0f)));
				if (const int fused = part.Int(P::Fused); fused > 1 && Form != RockForm::Cliff && Form != RockForm::Column) {
					for (int i = 0; i < fused; i++) {
						const float size = i == 0 ? 0.8f : 0.34f + 0.34f * Chance(key, 7500 + i * 5), a = i * 2.39996f + around + Either(key, 7501 + i * 5) * 0.5f, away = i == 0 ? 0.1f : 0.8f + 0.2f * Chance(key, 7502 + i * 5);
						const glm::vec3 room = Half * (1.0f - size);
						// (the smaller ones lean on the first, most of them on the ground)
						const glm::vec3 middle(std::cos(a) * room.x * away, i == 0 ? room.y * 0.6f : glm::mix(-room.y, room.y * 0.2f, std::pow(Chance(key, 7503 + i * 5), 1.6f)), std::sin(a) * room.z * away);
						const glm::vec3 axis = Unit(glm::vec3(Either(key, 7504 + i * 5) * 0.4f, 1.0f, Either(key, 7600 + i) * 0.4f));
						const float turn = Chance(key, 7650 + i) * kTau * (i == 0 ? 0.0f : 1.0f);
						Masses.push_back({ middle, glm::transpose(glm::mat3(Turned({ 1, 0, 0 }, axis, turn), Turned({ 0, 1, 0 }, axis, turn), Turned({ 0, 0, 1 }, axis, turn))), size });
					}
				}
				if (Form == RockForm::Column) {
					// Hexagons that are not quite that, each one broken at its own height
					const float wide = std::max(std::min(Half.x, Half.z) * 0.36f, 0.01f);
					const int nx = static_cast<int>(Half.x / wide) + 1, nz = static_cast<int>(Half.z / (wide * 0.866f)) + 1;
					for (int j = -nz; j <= nz; j++) for (int i = -nx; i <= nx; i++) {
						const uint64_t one = Mix(key, (j + 512) * 1024 + i + 512);
						const glm::vec2 at((i + (j & 1) * 0.5f + 0.16f * Either(one, 1)) * wide, (j * 0.866f + 0.16f * Either(one, 2)) * wide);
						const float out = glm::length(at / glm::vec2(Half.x, Half.z));
						if (out > 1.0f) continue;
						Columns.push_back({ at, Half.y * (1.0f - 1.1f * out * out * (0.3f + 0.7f * Chance(one, 3)) - 0.25f * Chance(one, 4)) });
					}
					if (Columns.empty()) Columns.push_back({ glm::vec2(0.0f), Half.y });
				}
			}

			float Base(const glm::vec3& p) const {
				float d;
				switch (Form) {
					case RockForm::Slab: case RockForm::Cliff: {
						const float round = std::min(Soft * 0.5f, std::min({ Half.x, Half.y, Half.z }) * 0.6f);
						const glm::vec3 q = glm::abs(p) - Half + round;
						d = glm::length(glm::max(q, glm::vec3(0.0f))) + std::min(std::max({ q.x, q.y, q.z }), 0.0f) - round;
						if (Form == RockForm::Cliff) {   // buttresses and gullies on its face, and it leans back
							const float shape = Noise(glm::vec3(p.x / Half.y * 2.2f, p.y / Half.y * 0.5f, 3.0f), Seed + 40u) * 0.6f + Noise(glm::vec3(p.x / Half.y * 5.5f, p.y / Half.y * 1.3f, 8.0f), Seed + 41u) * 0.28f;
							const float front = p.z - Half.z * (0.25f + 0.7f * shape - 0.25f * (p.y / Half.y));
							d = SmoothMax(d, front * 0.7f, Soft);
						}
						return d;
					}
					case RockForm::Column: {
						float a = FLT_MAX, b = FLT_MAX;
						const Column *closest = nullptr, *next = nullptr;
						for (const Column& c : Columns) {
							const float l = glm::distance(glm::vec2(p.x, p.z), c.At);
							if (l < a) { b = a; next = closest; a = l; closest = &c; } else if (l < b) { b = l; next = &c; }
						}
						const float wide = std::max(std::min(Half.x, Half.z) * 0.36f, 0.01f);
						const float gap = next ? (b * b - a * a) * 0.5f / std::max(glm::distance(closest->At, next->At), 1e-5f) : FLT_MAX;
						const float side = std::max(wide * 0.055f - gap, a - wide * 0.62f);
						// (dished where they broke across)
						const float top = p.y - closest->Top - 0.06f * wide * std::cos(std::min(a / wide, 1.0f) * kPi), joint = std::abs(glm::fract(p.y / (wide * 2.4f) + Chance(static_cast<uint64_t>(closest - Columns.data()), Seed)) - 0.5f) * wide * 2.4f;
						return SmoothMax(std::max(side, wide * 0.045f - joint - std::max(0.0f, gap - wide * 0.1f)), std::max(top, -Half.y - p.y), wide * 0.08f);
					}
					case RockForm::Spire: {
						const float t = glm::clamp(p.y / Half.y * 0.5f + 0.5f, 0.0f, 1.0f);
						const float wide = Of.Profile.At(t) * (1.0f - 0.62f * t) * (1.0f + 0.16f * Noise(glm::vec3(0.0f, t * 5.0f, 0.0f), Seed + 30u));
						const float r = glm::length(glm::vec2(p.x / Half.x, p.z / Half.z));
						return SmoothMax((r - wide) * std::min(Half.x, Half.z) * 0.8f, std::abs(p.y) - Half.y, Size * 0.05f);
					}
					default: {
						// (near enough to the distance to an egg)
						const glm::vec3 q = p / Half;
						const float k = glm::length(q), g = glm::length(q / Half);
						return g > 1e-6f ? k * (k - 1.0f) / g : -std::min({ Half.x, Half.y, Half.z });
					}
				}
			}

			// `edge`: how near it is to where two faces meet, 0..1
			float Broken(const glm::vec3& p, float* edge = nullptr) const {
				float d = Base(p), first = d, second = -FLT_MAX;
				for (const Cut& c : Cuts) {
					const float one = glm::dot(p, c.Normal) - c.Distance;
					if (edge) { if (one > first) { second = first; first = one; } else second = std::max(second, one); }
					d = SmoothMax(d, one, Soft);
				}
				if (edge) *edge = std::exp(-std::pow((first - second) / (Size * 0.055f), 2.0f));
				return d;
			}
			float Body(const glm::vec3& p, float* edge = nullptr) const {
				if (Masses.empty()) return Broken(p, edge);
				float d = FLT_MAX;
				for (const Mass& m : Masses) {
					float rim = 0.0f;
					const float one = Broken(m.Turn * (p - m.Middle) / m.Size, edge ? &rim : nullptr) * m.Size;
					if (edge && one < d) *edge = rim;
					d = d == FLT_MAX ? one : -SmoothMax(-d, -one, Size * (0.02f + 0.1f * Of.Get(P::Edge)));
				}
				return d;
			}

			// `vein`: 1 inside of one, falling to 0 around it
			float At(const glm::vec3& at, float* vein = nullptr) const {
				glm::vec3 p = at;
				if (Warp > 0.0f) {
					const glm::vec3 q = at * (1.6f / Size);
					p += Warp * glm::vec3(Noise(q, Seed), Noise(q + 31.7f, Seed + 1u), Noise(q + 71.3f, Seed + 2u));
				}
				const float flakes = Of.Get(P::Flakes), chips = Of.Get(P::Chips);
				float edge = 0.0f, d = Body(p, chips > 0.0f ? &edge : nullptr);
				if (flakes > 0.0f) {
					const float cell = Size * Of.Get(P::FlakeSize);
					const glm::vec3 q = Joints * (p + cell * 0.12f * glm::vec3(Noise(p * (1.7f / cell), Seed + 120u), Noise(p * (1.7f / cell) + 5.0f, Seed + 121u), Noise(p * (1.7f / cell) + 13.0f, Seed + 122u))) / cell * glm::vec3(1.0f, 1.9f, 1.25f);
					d += flakes * std::min(cell * 0.34f, Size * 0.12f) * (Ledges(q, Seed + 123u) + 0.42f * Ledges(q * 2.3f + 7.0f, Seed + 127u) + 0.16f * Ledges(q * 5.1f + 3.0f, Seed + 131u));
				}
				if (chips > 0.0f && edge > 0.01f) d += chips * edge * Size * 0.06f * std::max(0.0f, Ledges(p * (7.0f / Size), Seed + 135u) + 0.6f * Ledges(p * (17.0f / Size), Seed + 139u) - 0.45f);

				if (const float layers = Of.Get(P::Strata); layers > 0.5f) {
					const float thick = 2.0f * Half.y / layers, y = glm::dot(p, Bed) / thick + 0.35f * Noise(at * (1.3f / Size), Seed + 50u) + 100.0f;
					// (none as thick as the last)
					const float uneven = y + 0.32f * std::sin(y * 2.1f + Seed % 7) + 0.2f * std::sin(y * 0.77f);
					const int layer = static_cast<int>(std::floor(uneven));
					const float in = uneven - layer, hard = LatticeValue(layer, 0, 0, Seed + 51u), over = LatticeValue(layer + 1, 0, 0, Seed + 51u);
					const float soft = 1.0f - glm::mix(hard, over, Smooth(0.86f, 1.0f, in)), groove = std::exp(-std::pow(std::min(in, 1.0f - in) * 11.0f, 2.0f));
					d += Of.Get(P::StrataDepth) * std::min(Size * 0.16f, thick * 0.75f) * (soft * (0.75f + 0.4f * Noise(at * (5.0f / Size), Seed + 52u)) + 0.35f * groove);
				}
				// Three families of fractures: two upright that cross and one lying. Each block sits a little in or out
				if (const float joints = Of.Get(P::Joints); joints > 0.0f) {
					const float apart = Size * Of.Get(P::JointSpacing), turn = glm::radians(Of.Get(P::JointTurn)), lean = glm::radians(Of.Get(P::JointLean));
					const glm::vec3 q = p + apart * 0.12f * glm::vec3(Noise(p * (1.6f / apart), Seed + 140u), Noise(p * (1.6f / apart) + 7.0f, Seed + 141u), Noise(p * (1.6f / apart) + 15.0f, Seed + 142u));
					const auto upright = [&](float a) { return glm::vec3(std::cos(a) * std::cos(lean), std::sin(lean), std::sin(a) * std::cos(lean)); };
					const glm::vec3 sets[3] = { upright(turn), upright(turn + glm::radians(75.0f)), Bed };
					int block[3];
					float nearest = FLT_MAX;
					for (int i = 0; i < 3; i++) {
						const float at = glm::dot(q, sets[i]) / (apart * (1.0f + 0.23f * i)) + 0.37f * i;
						block[i] = static_cast<int>(std::floor(at));
						nearest = std::min(nearest, std::min(at - block[i], block[i] + 1.0f - at) * apart);
					}
					// (towards the fracture both sides come to the same: it would be a step that no grid can follow)
					const float wide = std::max(apart * 0.07f * joints, Cell * 1.1f);
					d += joints * std::min(apart * 0.16f, Size * 0.07f) * (LatticeValue(block[0], block[1], block[2], Seed + 143u) - 0.4f) * Smooth(0.0f, std::max(apart * 0.14f, Cell * 2.5f), nearest);
					d = std::max(d, std::min(wide - nearest, d + Size * 0.12f * joints));
				}
				if (const float run = Of.Get(P::Erosion); run > 0.0f) {
					const glm::vec3 q(p.x * 9.0f / Size, p.y * 0.9f / Size, p.z * 9.0f / Size);
					const float furrow = 1.0f - std::abs(Noise(q, Seed + 60u));
					d += run * Size * 0.075f * furrow * furrow * furrow * furrow;
				}
				if (Rough > 0.0f) {
					const float much = Rough * Size * 0.10f * std::min(1.0f, Of.Get(P::RoughSize) * 1.5f) * (Form == RockForm::Pebble ? 0.35f : 1.0f);
					d -= much * Fractal(p * RoughScale * 1.4f, 5, Seed + 70u);
					const float sharp = 1.0f - std::abs(Noise(p * (RoughScale * 3.1f), Seed + 80u));
					if (Form != RockForm::Pebble) d += much * 0.35f * (sharp * sharp - 0.5f);
				}
				if (const float cracks = Of.Get(P::Cracks); cracks > 0.05f) {
					const float cell = Size * 1.3f / cracks;
					const glm::vec3 q = p + cell * 0.22f * glm::vec3(Noise(p * (2.3f / cell), Seed + 90u), Noise(p * (2.3f / cell) + 9.0f, Seed + 91u), Noise(p * (2.3f / cell) + 19.0f, Seed + 92u));
					const float wide = cell * 0.075f * glm::clamp(0.55f + 0.9f * Noise(p * (0.9f / cell), Seed + 93u), 0.0f, 1.0f), wall = ToWall(q / cell, Seed + 94u) * cell;
					d = std::max(d, std::min(wide - wall, d + Of.Get(P::CrackDepth) * Size * 0.22f));
				}
				if (const float holes = Of.Get(P::Holes); holes > 0.0f) {
					float cell = Size * Of.Get(P::HoleSize) * 1.6f;
					for (int octave = 0; octave < 2; octave++, cell *= 0.45f) {
						const glm::vec3 q = p / cell, corner = glm::floor(q);
						for (int k = 0; k <= 1; k++) for (int j = 0; j <= 1; j++) for (int i = 0; i <= 1; i++) {
							const glm::vec3 c = corner + glm::vec3(i, j, k) - glm::vec3(q.x - corner.x < 0.5f ? 1 : 0, q.y - corner.y < 0.5f ? 1 : 0, q.z - corner.z < 0.5f ? 1 : 0);
							const int x = static_cast<int>(c.x), y = static_cast<int>(c.y), z = static_cast<int>(c.z);
							if (LatticeValue(x, y, z, Seed + 100u) > holes) continue;
							const glm::vec3 middle = c + 0.5f + 0.2f * (glm::vec3(LatticeValue(x, y, z, Seed + 101u), LatticeValue(x, y, z, Seed + 102u), LatticeValue(x, y, z, Seed + 103u)) * 2.0f - 1.0f);
							const float r = 0.16f + 0.16f * LatticeValue(x, y, z, Seed + 104u);
							d = SmoothMax(d, (r - glm::distance(q, middle)) * cell, cell * 0.06f);
						}
					}
				}
				if (const float veins = Of.Get(P::Veins); veins > 0.05f) {
					const float cell = Size * 1.5f / veins;
					const glm::vec3 q = p + cell * 0.3f * glm::vec3(Noise(p * (1.9f / cell), Seed + 110u), Noise(p * (1.9f / cell) + 7.0f, Seed + 111u), Noise(p * (1.9f / cell) + 17.0f, Seed + 112u));
					const float wide = Size * Of.Get(P::VeinWidth) * glm::clamp(0.45f + 1.3f * Noise(p * (1.1f / cell), Seed + 113u), 0.0f, 1.6f), wall = ToWall(q / cell, Seed + 114u) * cell;
					const float in = wide > 1e-6f ? 1.0f - Smooth(0.6f, 1.9f, wall / wide) : 0.0f;
					d -= Of.Get(P::VeinDepth) * in * Size * Of.Get(P::VeinWidth) * 2.2f;
					if (vein) *vein = wide > 1e-6f ? 1.0f - Smooth(0.75f, 1.5f, wall / wide) : 0.0f;
				}
				else if (vein) *vein = 0.0f;
				return d;
			}
			// How easily it wears there, 0..1: the soft beds more
			float Softness(const glm::vec3& p) const {
				const float layers = Of.Get(P::Strata);
				if (layers <= 0.5f) return 0.6f;
				const float y = glm::dot(p, Bed) * layers / (2.0f * Half.y) + 100.0f;
				const float uneven = y + 0.32f * std::sin(y * 2.1f + Seed % 7) + 0.2f * std::sin(y * 0.77f);
				return 0.35f + 0.65f * (1.0f - LatticeValue(static_cast<int>(std::floor(uneven)), 0, 0, Seed + 51u));
			}
			// The most that all that can move the skin of the base from where it is
			float Reach() const { return Warp * 1.8f + Size * (0.2f * Rough + 0.16f * Of.Get(P::StrataDepth) * (Of.Get(P::Strata) > 0.5f) + 0.08f * Of.Get(P::Erosion) + 0.2f * std::abs(Of.Get(P::VeinWidth)) + 0.19f * Of.Get(P::Flakes) + 0.07f * Of.Get(P::Chips) + 0.19f * Of.Get(P::Joints)); }
		};

		// Slices of the work, each one for whoever is free
		template<typename F> void Shared(int count, const F& work) {
			const int hands = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 2, 1, 12);
			if (count < 8 || hands == 1) { for (int i = 0; i < count; i++) work(i); return; }
			std::atomic<int> next{ 0 };
			const auto run = [&] { for (int i = next++; i < count; i = next++) work(i); };
			std::vector<std::jthread> threads;
			for (int t = 1; t < hands; t++) threads.emplace_back(run);
			run();
		}

		Stone Carve(const Part& part, uint64_t key, int cells, const std::function<bool()>& stop) {
			Field field(part, key);
			const float large = 2.0f * std::max({ field.Half.x, field.Half.y, field.Half.z }), step = large / cells, margin = step * 2.5f + field.Warp + (part.Get(P::VeinDepth) > 0 ? field.Size * part.Get(P::VeinWidth) * 2.5f : 0.0f) + field.Size * 0.1f * field.Rough;
			field.Cell = step;
			const glm::vec3 low = -field.Half - margin;
			const glm::ivec3 n = glm::min(glm::ivec3(glm::ceil((field.Half + margin) * 2.0f / step)) + 1, glm::ivec3(260));
			const auto at = [&](int x, int y, int z) { return static_cast<size_t>(z) * n.x * n.y + static_cast<size_t>(y) * n.x + x; };
			const auto where = [&](int x, int y, int z) { return low + glm::vec3(x, y, z) * step; };

			// Blocks far from the skin are not worth asking about
			constexpr int kBlock = 6;
			std::vector<float> value(static_cast<size_t>(n.x) * n.y * n.z, 1.0f);
			const glm::ivec3 blocks = (n + kBlock - 1) / kBlock;
			const float reachAway = field.Reach() + step * kBlock * 0.9f;
			const bool fine = field.Form == RockForm::Column;   // (its base is not a distance everywhere)
			Shared(blocks.z * blocks.y, [&](int row) {
				if (stop && stop()) return;
				const int bz = row / blocks.y, by = row % blocks.y;
				for (int bx = 0; bx < blocks.x; bx++) {
					const glm::vec3 middle = where(bx * kBlock, by * kBlock, bz * kBlock) + step * (kBlock - 1) * 0.5f;
					const float base = field.Body(middle);
					const bool skip = !fine && std::abs(base) > reachAway * 1.35f && !(base < 0.0f && (part.Get(P::Cracks) > 0.05f || part.Get(P::Holes) > 0.0f) && -base < reachAway * 1.35f + field.Size * 0.3f);
					for (int z = bz * kBlock; z < std::min(n.z, (bz + 1) * kBlock); z++) for (int y = by * kBlock; y < std::min(n.y, (by + 1) * kBlock); y++) for (int x = bx * kBlock; x < std::min(n.x, (bx + 1) * kBlock); x++)
						value[at(x, y, z)] = x == 0 || y == 0 || z == 0 || x == n.x - 1 || y == n.y - 1 || z == n.z - 1 ? step : skip ? base : field.At(where(x, y, z));
				}
			});
			Stone stone;
			if (stop && stop()) return stone;

			// One point per cell the skin goes through, in the middle of where it cuts its edges
			std::vector<int> pointOf(value.size(), -1);
			std::vector<glm::vec3> points;
			for (int z = 0; z + 1 < n.z; z++) for (int y = 0; y + 1 < n.y; y++) for (int x = 0; x + 1 < n.x; x++) {
				float v[8];
				int inside = 0;
				for (int k = 0; k < 8; k++) { v[k] = value[at(x + (k & 1), y + (k >> 1 & 1), z + (k >> 2))]; inside += v[k] < 0.0f; }
				if (inside == 0 || inside == 8) continue;
				glm::vec3 sum(0.0f);
				int count = 0;
				for (int k = 0; k < 8; k++) for (int axis = 0; axis < 3; axis++) {
					const int other = k | (1 << axis);
					if (other == k || (v[k] < 0.0f) == (v[other] < 0.0f)) continue;
					glm::vec3 p(k & 1, k >> 1 & 1, k >> 2);
					p[axis] = v[k] / (v[k] - v[other]);
					sum += p; count++;
				}
				pointOf[at(x, y, z)] = static_cast<int>(points.size());
				points.push_back(where(x, y, z) + sum / static_cast<float>(count) * step);
			}
			// A square for each edge of the grid that the skin cuts
			std::vector<uint32_t>& indices = stone.Indices;
			for (int z = 1; z + 1 < n.z; z++) for (int y = 1; y + 1 < n.y; y++) for (int x = 1; x + 1 < n.x; x++) {
				const float v = value[at(x, y, z)];
				for (int axis = 0; axis < 3; axis++) {
					const float o = value[at(x + (axis == 0), y + (axis == 1), z + (axis == 2))];
					if ((v < 0.0f) == (o < 0.0f)) continue;
					const glm::ivec3 b(axis == 2, axis == 0, axis == 1), c(axis == 1, axis == 2, axis == 0);   // the other two, in order
					const auto cell = [&](int i, int j) { return static_cast<uint32_t>(pointOf[at(x - b.x * i - c.x * j, y - b.y * i - c.y * j, z - b.z * i - c.z * j)]); };
					uint32_t q[4] = { cell(1, 1), cell(0, 1), cell(0, 0), cell(1, 0) };
					if (v >= 0.0f) std::swap(q[1], q[3]);
					if (glm::distance(points[q[0]], points[q[2]]) <= glm::distance(points[q[1]], points[q[3]])) indices.insert(indices.end(), { q[0], q[1], q[2], q[0], q[2], q[3] });
					else indices.insert(indices.end(), { q[1], q[2], q[3], q[1], q[3], q[0] });
				}
			}
			if (points.empty()) return stone;
			if (!fine) {	// What the cuts and the wear left loose does not stay in the air: only the largest piece is the stone
				std::vector<uint32_t> of(points.size());
				for (uint32_t i = 0; i < of.size(); i++) of[i] = i;
				const auto root = [&](uint32_t i) { while (of[i] != i) i = of[i] = of[of[i]]; return i; };
				for (size_t i = 0; i < indices.size(); i += 3) for (int k = 1; k < 3; k++) if (const uint32_t a = root(indices[i]), b = root(indices[i + k]); a != b) of[std::max(a, b)] = std::min(a, b);
				std::vector<uint32_t> many(points.size(), 0);
				for (uint32_t i = 0; i < of.size(); i++) many[root(i)]++;
				const uint32_t largest = static_cast<uint32_t>(std::max_element(many.begin(), many.end()) - many.begin());
				if (many[largest] < points.size()) {
					std::vector<uint32_t> now(points.size(), UINT32_MAX);
					uint32_t kept = 0;
					for (uint32_t i = 0; i < of.size(); i++) if (root(i) == largest) { points[kept] = points[i]; now[i] = kept++; }
					points.resize(kept);
					size_t to = 0;
					for (size_t i = 0; i < indices.size(); i += 3) if (now[indices[i]] != UINT32_MAX) for (int k = 0; k < 3; k++) indices[to++] = now[indices[i + k]];
					indices.resize(to);
				}
			}

			const int count = static_cast<int>(points.size()), slices = (count + 255) / 256;
			std::vector<glm::vec3> normals(count);
			const auto normalAt = [&](const glm::vec3& p, float e) {
				const float a = field.At(p + glm::vec3(e, -e, -e)), b = field.At(p + glm::vec3(-e, -e, e)), c = field.At(p + glm::vec3(-e, e, -e)), d = field.At(p + glm::vec3(e, e, e));
				return std::make_pair(glm::vec3(a - b - c + d, -a - b + c + d, -a + b - c + d) / (4.0f * e), (a + b + c + d) * 0.25f);
			};
			const auto each = [&](const auto& work) { Shared(slices, [&](int s) { if (stop && stop()) return; for (int i = s * 256; i < std::min(count, (s + 1) * 256); i++) work(i); }); };
			each([&](int i) {
				const auto [g, d] = normalAt(points[i], step * 0.3f);
				const float l = glm::length(g);
				normals[i] = Unit(g);
				if (l > 0.2f) points[i] -= normals[i] * glm::clamp(d / l, -step * 0.7f, step * 0.7f);
			});
			// Who is next to whom
			std::vector<uint32_t> start(count + 1, 0);
			for (uint32_t v : indices) start[v + 1]++;
			for (int i = 0; i < count; i++) start[i + 1] += start[i];
			std::vector<uint32_t> next(indices.size()), fill(start.begin(), start.end() - 1);
			for (size_t i = 0; i < indices.size(); i += 3) for (int k = 0; k < 3; k++) next[fill[indices[i + k]]++] = indices[i + (k + 1) % 3];
			// To where the planes around it meet: an edge or a corner, if there is one
			if (part.Get(P::Edge) < 0.6f) {
				std::vector<glm::vec3> moved = points;
				each([&](int i) {
					glm::mat3 a(0.0f);
					glm::vec3 b(0.0f), middle = points[i];
					float least = 1.0f;
					const auto add = [&](uint32_t j) { const glm::vec3 m = normals[j]; a += glm::outerProduct(m, m); b += m * glm::dot(m, points[j] - middle); least = std::min(least, glm::dot(m, normals[i])); };
					add(i);
					for (uint32_t k = start[i]; k < start[i + 1]; k++) add(next[k]);
					if (least > 0.88f) return;
					const glm::mat3 held = a + glm::mat3(0.12f);
					const glm::vec3 to = glm::inverse(held) * b;
					const float l = glm::length(to);
					moved[i] = middle + (l > step * 0.6f ? to * (step * 0.6f / l) : to);
				});
				points = std::move(moved);
			}
			each([&](int i) { normals[i] = Unit(normalAt(points[i], step * 0.45f).first, normals[i]); });

			// Worn edges: what sticks out moves towards its neighbours, more where the stone is soft
			if (const float wear = part.Get(P::Wear); wear > 0.0f) {
				std::vector<glm::vec3> moved = points;
				for (int pass = 0; pass < 6; pass++) {
					each([&](int i) {
						const uint32_t many = start[i + 1] - start[i];
						if (!many) return;
						glm::vec3 middle(0.0f);
						for (uint32_t k = start[i]; k < start[i + 1]; k++) middle += points[next[k]];
						middle /= static_cast<float>(many);
						const float sticks = Smooth(0.01f, 0.25f, glm::dot(points[i] - middle, normals[i]) / step);
						moved[i] = glm::mix(points[i], middle, wear * sticks * field.Softness(points[i]));
					});
					points = moved;
				}
				std::vector<glm::vec3> sum(count, glm::vec3(0.0f));
				for (size_t i = 0; i < indices.size(); i += 3) {
					const glm::vec3 n = glm::cross(points[indices[i + 1]] - points[indices[i]], points[indices[i + 2]] - points[indices[i]]);
					for (int k = 0; k < 3; k++) sum[indices[i + k]] += n;
				}
				each([&](int i) { normals[i] = Unit(glm::mix(normals[i], Unit(sum[i], normals[i]), wear), normals[i]); });
			}

			// Hollows and edges, from how the skin bends around a point; then a little further out
			std::vector<float> bend(count), blurred(count);
			each([&](int i) {
				glm::vec3 around(0.0f);
				const uint32_t many = start[i + 1] - start[i];
				for (uint32_t k = start[i]; k < start[i + 1]; k++) around += points[next[k]] - points[i];
				bend[i] = many ? -glm::dot(around / static_cast<float>(many), normals[i]) / step : 0.0f;
			});
			for (int pass = 0; pass < 2; pass++) {
				each([&](int i) {
					float sum = bend[i] * 2.0f;
					for (uint32_t k = start[i]; k < start[i + 1]; k++) sum += bend[next[k]];
					blurred[i] = sum / (2.0f + start[i + 1] - start[i]);
				});
				std::swap(bend, blurred);
			}
			stone.Vertices.resize(count);
			each([&](int i) {
				Vertex v{};
				const glm::vec3 p = points[i], m = normals[i];
				float vein = 0.0f, dark = 0.0f;
				field.At(p, &vein);
				for (float t : { 0.05f, 0.14f, 0.32f }) dark += std::max(0.0f, t * field.Size - field.At(p + m * (t * field.Size))) / (t * field.Size);
				v.Position = p;
				v.Normal = m;
				v.TexCoords = std::abs(m.y) > 0.7f ? glm::vec2(p.x, p.z) : std::abs(m.x) > std::abs(m.z) ? glm::vec2(p.z, p.y) : glm::vec2(p.x, p.y);
				v.TexCoords1 = { Chance(key, 7900), glm::clamp(p.y / field.Half.y * 0.5f + 0.5f, 0.0f, 1.0f) };
				v.Color = { glm::clamp(0.5f + bend[i] * 1.6f, 0.0f, 1.0f), glm::dot(p, field.Bed), vein, glm::clamp(1.0f - dark * 0.42f, 0.12f, 1.0f) };
				stone.Vertices[i] = v;
			});
			if (stop && stop()) return {};
			return stone;
		}
	}

	void MakeRock(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		constexpr int kVariants = 6;
		const int amount = part.Int(P::Amount);
		size_t made = 0;
		for (const auto& [id, stone] : w.Stones) made += id == part.Id;
		const Stone* stone = nullptr;
		if (made < kVariants) {
			const float share = amount > 1 || part.On ? std::pow(static_cast<float>(std::max(amount, 4)), -0.33f) : 1.0f;
			const int cells = std::clamp(static_cast<int>(72.0f * std::sqrt(part.Get(P::Detail) * w.Of.Detail) * share), 9, 220);
			w.Stones.push_back({ part.Id, Carve(part, site.Key, cells, w.Stop) });
			stone = &w.Stones.back().second;
		}
		else {
			int which = static_cast<int>(Chance(site.Key, 7950) * kVariants) % kVariants;
			for (const auto& [id, one] : w.Stones) if (id == part.Id && which-- == 0) { stone = &one; break; }
		}
		if (!stone || stone->Indices.empty()) return;

		const float half = part.Get(P::Length) * 0.5f;
		const glm::vec3 y = site.Direction, spun = amount > 1 || part.On ? Turned(Across(y), y, Chance(site.Key, 7951) * kTau) : glm::vec3(1, 0, 0), x = Unit(spun - y * glm::dot(spun, y), Across(y)), z = glm::cross(x, y);
		// (from its real foot: layers and wear take from below too)
		float foot = 0.0f;
		for (const Vertex& v : stone->Vertices) foot = std::min(foot, v.Position.y);
		const glm::vec3 middle = site.Position - y * ((foot + 2.0f * half * part.Get(P::Sink)) * site.Scale);
		const float random = Chance(site.Key, 7900);
		const std::shared_ptr<const Scan> scan = FindScan(part.Scan);
		const float deep = scan && scan->Skin && !scan->Relief.empty() ? std::min(scan->Depth * part.Get(P::Relief) * part.Get(P::PatternSize) / w.Of.Size, half * site.Scale * 0.2f) : 0.0f;
		const size_t index = w.SurfaceOf(part, Skin::Outside);
		Surface& s = w.Out.Surfaces[index];
		Piece piece;
		piece.Of = &part;
		piece.Key = site.Key;
		piece.Length = 2.0f * half * site.Scale;
		piece.Moment = site.Moment;
		piece.Scale = site.Scale;
		piece.Surface = index;
		piece.FirstIndex = s.Indices.size();
		const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
		for (Vertex v : stone->Vertices) {
			const glm::vec3 p = v.Position * site.Scale, n = v.Normal;
			v.Position = middle + x * p.x + y * p.y + z * p.z;
			v.Normal = x * n.x + y * n.y + z * n.z;
			// (the picture falls on it from three sides, as in lnx_nature_box)
			if (deep > 0.0f) {
				const glm::vec3 at = v.Position * w.Of.Size / part.Get(P::PatternSize);
				glm::vec3 side = glm::abs(v.Normal);
				side = side * side * side * side; side /= side.x + side.y + side.z;
				const glm::vec2 meters = scan->Meters;
				const float h = side.x * scan->ReliefAt(glm::vec2(at.z, at.y) / meters) + side.y * scan->ReliefAt(glm::vec2(at.x, at.z) / meters) + side.z * scan->ReliefAt(glm::vec2(at.x, at.y) / meters);
				v.Position += v.Normal * (h * deep);
			}
			v.TexCoords *= site.Scale;
			v.Color.g *= site.Scale;
			v.TexCoords1.x = random;
			s.Vertices.push_back(v);
		}
		for (uint32_t i : stone->Indices) s.Indices.push_back(first + i);
		piece.IndexCount = s.Indices.size() - piece.FirstIndex;
		const float wide = std::min(part.Get(P::Width), part.Get(P::Depth)) * 0.35f * site.Scale;
		piece.Line = { { middle - y * (half * site.Scale), y, x, wide, 0.0f, 0.0f }, { middle, y, x, wide, half * site.Scale, 0.5f }, { middle + y * (half * site.Scale), y, x, wide * 0.4f, 2.0f * half * site.Scale, 1.0f } };
		pieces.push_back(std::move(piece));
	}

}
