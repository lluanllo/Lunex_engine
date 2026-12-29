#include "stpch.h"
#include "LooseMesh.h"

#include "LooseField.h"
#include "LooseGrains.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

namespace Lunex {

	namespace {
		constexpr float kSunk = 0.02f;               // metres under the ground where there is no material
		constexpr float kFlat = 0.0015f;             // metres that a coarser mesh may be wrong by

		// 0..1, always the same for the same number
		float Hash(uint32_t v) {
			v = (v ^ (v >> 16)) * 0x7feb352du;
			v = (v ^ (v >> 15)) * 0x846ca68bu;
			return static_cast<float>((v ^ (v >> 16)) >> 8) / 16777216.0f;
		}

		// The corners of the mesh are the middles of the cells, and one more all round at the edge of the field
		struct Lattice {
			const LooseField& F;
			int Width, Height;
			float Lumps;

			Lattice(const LooseField& field, float lumps) : F(field), Width(field.Across()), Height(field.Along()), Lumps(lumps) {}
			bool Edge(int x, int z) const { return x < 0 || z < 0 || x >= Width || z >= Height; }
			glm::ivec2 In(int x, int z) const { return { std::clamp(x, 0, Width - 1), std::clamp(z, 0, Height - 1) }; }
			glm::vec2 At(int x, int z) const {
				const glm::vec2 size = F.Size();
				return { std::clamp((static_cast<float>(x) + 0.5f) * F.Cell(), 0.0f, size.x), std::clamp((static_cast<float>(z) + 0.5f) * F.Cell(), 0.0f, size.y) };
			}
			float Bed(int x, int z) const { const glm::ivec2 p = In(x, z); return F.Bed(p.x, p.y); }
			float Thick(int x, int z) const { return Edge(x, z) ? 0.0f : F.Thick(x, z); }
			// (thin, it goes into the ground: its outline is where they meet)
			float Shown(int x, int z) const {
				float thick = Thick(x, z);
				// (its outline goes between the cells, not along them)
				if (thick < 0.6f * F.Cell()) {
					float sum = 4.0f * thick;
					for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++)
						if (dx || dz) sum += (dx && dz ? 1.0f : 2.0f) * (std::abs(Bed(x + dx, z + dz) - Bed(x, z)) < F.Cell() ? std::min(Thick(x + dx, z + dz), F.Cell()) : thick);
					thick = sum / 16.0f;
				}
				const float k = std::clamp(thick / kSunk, 0.0f, 1.0f);
				const float stirred = Lumps > 0.0f && !Edge(x, z) ? F.Stirred(x, z) : 0.0f;
				return Bed(x, z) + thick - kSunk * (1.0f - k * k * (3.0f - 2.0f * k)) + Lumps * stirred * k * (Hash(static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(z) * 19349663u) - 0.35f);
			}
		};

		// A lump: a ball of 20 faces, each corner of it pulled in or out, a little flat. The larger ones, of 80
		struct Ball {
			std::array<glm::vec3, 12> At;
			static constexpr uint8_t kFaces[20][3] = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
				{ 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
			Ball() {
				const float t = 1.6180340f, s = 1.0f / std::sqrt(1.0f + t * t);
				At = { glm::vec3(-1, t, 0), { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t }, { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
				for (glm::vec3& p : At) p *= s;
			}
		};
		struct FineBall {
			std::vector<glm::vec3> At;
			std::vector<uint32_t> Faces;
			FineBall() {
				const Ball ball;
				At.assign(ball.At.begin(), ball.At.end());
				std::map<std::pair<uint32_t, uint32_t>, uint32_t> middles;
				const auto middle = [&](uint32_t a, uint32_t b) {
					const auto [it, isNew] = middles.try_emplace(std::minmax(a, b), static_cast<uint32_t>(At.size()));
					if (isNew) At.push_back(glm::normalize(At[a] + At[b]));
					return it->second;
				};
				for (const auto& f : Ball::kFaces) {
					const uint32_t a = f[0], b = f[1], c = f[2], ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
					Faces.insert(Faces.end(), { a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca });
				}
			}
		};
		constexpr size_t kLumpVertices = 12, kStoneVertices = 60, kLumpIndices = 60;

		void PutLump(LooseTileMesh& out, const LooseGrains::Grain& g, const glm::vec3& at, const glm::mat4& toModel, const glm::mat3& turnNormals, bool stone, float scale, bool fine = false) {
			static const Ball ball;
			static const FineBall fineBall;
			const auto first = static_cast<uint32_t>(out.Vertices.size());
			const float lean = Hash(g.Seed) * 6.2831853f;
			const glm::vec3 axis(std::cos(lean) * 0.8f, 0.6f, std::sin(lean) * 0.8f);
			const float c = std::cos(g.Turn), s = std::sin(g.Turn);
			const glm::vec3 wide(0.85f + 0.4f * Hash(g.Seed + 1u), 0.6f + 0.3f * Hash(g.Seed + 2u), 0.85f + 0.4f * Hash(g.Seed + 3u));
			const auto turned = [&](const glm::vec3& v) { return v * c + glm::cross(axis, v) * s + axis * glm::dot(axis, v) * (1.0f - c); };
			std::array<glm::vec3, 12> corners, normals;
			for (uint32_t i = 0; i < 12; i++) {
				const float r = 0.72f + 0.56f * Hash(g.Seed * 31u + i);
				corners[i] = at + turned(ball.At[i] * wide * r) * g.Radius * scale;
				normals[i] = turned(glm::normalize(ball.At[i] / wide));
			}
			const glm::vec2 uv = glm::vec2(at.x, at.z) + 7.0f * Hash(g.Seed + 9u);
			const auto put = [&](const glm::vec3& p, const glm::vec3& n) {
				Vertex v;
				v.Position = glm::vec3(toModel * glm::vec4(p, 1.0f));
				v.Normal = glm::normalize(turnNormals * n);
				v.TexCoords = v.TexCoords1 = uv + glm::vec2(p.x - at.x + 0.5f * (p.y - at.y), p.z - at.z);
				const glm::vec3 side = std::abs(v.Normal.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
				v.Tangent = glm::normalize(side - v.Normal * glm::dot(side, v.Normal));
				v.Bitangent = glm::cross(v.Normal, v.Tangent);
				v.EntityID = -1;
				v.Color = { 0.0f, 0.1f, 0.0f, 0.5f };
				out.Vertices.push_back(v);
			};
			if (stone) {
				for (uint32_t f = 0; f < 20; f++) {
					const glm::vec3 &a = corners[Ball::kFaces[f][0]], &b = corners[Ball::kFaces[f][1]], &d = corners[Ball::kFaces[f][2]];
					const glm::vec3 across = glm::cross(b - a, d - a);
					const glm::vec3 n = glm::dot(across, across) > 1e-18f ? glm::normalize(across) : normals[Ball::kFaces[f][0]];
					put(a, n); put(b, n); put(d, n);
					out.Indices.insert(out.Indices.end(), { first + f * 3, first + f * 3 + 1, first + f * 3 + 2 });
				}
				return;
			}
			if (fine) {
				// Three knobs stick out of it, and all of it is rough: crumbs that hold together
				glm::vec3 knobs[3];
				for (uint32_t k = 0; k < 3; k++) knobs[k] = glm::normalize(glm::vec3(Hash(g.Seed + 20u + k), Hash(g.Seed + 30u + k), Hash(g.Seed + 40u + k)) * 2.0f - 1.0f + 1e-3f);
				std::vector<glm::vec3> places(fineBall.At.size()), out3(fineBall.At.size(), glm::vec3(0.0f));
				for (uint32_t i = 0; i < places.size(); i++) {
					float r = 0.62f + 0.34f * Hash(g.Seed * 31u + i);
					for (const glm::vec3& k : knobs) { const float d = std::max(glm::dot(fineBall.At[i], k), 0.0f); r += 0.42f * d * d * d * d; }
					places[i] = at + turned(fineBall.At[i] * wide * r) * g.Radius * scale;
				}
				for (size_t t = 0; t < fineBall.Faces.size(); t += 3) {
					const uint32_t a = fineBall.Faces[t], b = fineBall.Faces[t + 1], d = fineBall.Faces[t + 2];
					const glm::vec3 across = glm::cross(places[b] - places[a], places[d] - places[a]);
					out3[a] += across; out3[b] += across; out3[d] += across;
				}
				for (uint32_t i = 0; i < places.size(); i++) put(places[i], glm::dot(out3[i], out3[i]) > 1e-24f ? glm::normalize(out3[i]) : turned(fineBall.At[i]));
				for (uint32_t i : fineBall.Faces) out.Indices.push_back(first + i);
				return;
			}
			for (uint32_t i = 0; i < 12; i++) put(corners[i], normals[i]);
			for (const auto& f : Ball::kFaces) out.Indices.insert(out.Indices.end(), { first + f[0], first + f[1], first + f[2] });
		}
	}

	LooseTileMesh BuildLooseTile(const LooseField& field, int tile, const glm::mat4& toModel, const LooseLook& look) {
		LooseTileMesh out;
		constexpr int kTile = LooseField::kTile;
		const Lattice on(field, look.Lumps);
		const int tx = tile % field.TilesAcross(), tz = tile / field.TilesAcross();
		// (its first line is the last one of the tile before it)
		const int x0 = tx * kTile - 1, z0 = tz * kTile - 1;
		const int x1 = tx == field.TilesAcross() - 1 ? field.Across() : x0 + kTile, z1 = tz == field.TilesAlong() - 1 ? field.Along() : z0 + kTile;
		const int nx = x1 - x0, nz = z1 - z0;

		std::vector<float> shown(static_cast<size_t>(nx + 1) * (nz + 1));
		const auto at = [&](int x, int z) -> float& { return shown[static_cast<size_t>(z) * (nx + 1) + x]; };
		bool any = false;
		for (int z = 0; z <= nz; z++) for (int x = 0; x <= nx; x++) {
			at(x, z) = on.Shown(x0 + x, z0 + z);
			any |= on.Thick(x0 + x, z0 + z) > 1e-3f;
		}
		const std::vector<LooseGrains::Grain>* lumps = look.Grains ? &look.Grains->RestingIn(tile) : nullptr;
		const auto withLumps = [&] {
			if (!lumps || lumps->empty()) return;
			const glm::mat3 turn = glm::transpose(glm::inverse(glm::mat3(toModel)));
			out.Vertices.reserve(out.Vertices.size() + lumps->size() * (look.Stones ? kStoneVertices : kLumpVertices));
			out.Indices.reserve(out.Indices.size() + lumps->size() * kLumpIndices);
			for (const LooseGrains::Grain& g : *lumps) {
				float height, thick;
				if (field.TopAt({ g.At.x, g.At.z }, height, thick)) PutLump(out, g, { g.At.x, height + look.Grains->Over(g), g.At.z }, toModel, turn, look.Stones, 1.0f, g.Radius > 0.55f * look.Grains->GetKind().Size);
			}
		};
		if (!any) { withLumps(); return out; }

		// Where the ground jumps higher than what lies on the lower side, it is cut: two edges, not a wall of it
		const float jump = std::max(0.08f, 1.5f * field.Cell());
		const auto cut = [&](int x, int z, float& high, float& low) {
			high = -LooseField::kNothing;
			low = LooseField::kNothing;
			for (int k = 0; k < 4; k++) {
				const int px = x0 + x + (k & 1), pz = z0 + z + (k >> 1);
				high = std::max(high, on.Bed(px, pz));
				low = std::min(low, on.Bed(px, pz) + on.Thick(px, pz));
			}
			return high - low > jump;
		};

		const float flatTo = std::max(kFlat, 0.06f * field.Cell());
		int step = 1;
		if (nx == kTile && nz == kTile) {
			for (int s = 8; s > 1 && step == 1; s /= 2) {
				bool fits = true;
				for (int z = 0; z < nz && fits; z++) for (int x = 0; x < nx && fits; x++) {
					float high, low;
					if (cut(x, z, high, low)) { fits = false; break; }
					const int ax = x / s * s, az = z / s * s;
					const float u = static_cast<float>(x - ax) / static_cast<float>(s), v = static_cast<float>(z - az) / static_cast<float>(s);
					// (as the two triangles of the square go)
					const float a = at(ax, az), b = at(ax + s, az), c = at(ax, az + s), d = at(ax + s, az + s);
					const float flat = u + v <= 1.0f ? a + (b - a) * u + (c - a) * v : d + (c - d) * (1.0f - u) + (b - d) * (1.0f - v);
					fits = std::abs(flat - at(x, z)) < flatTo && std::abs(field.Packed(std::clamp(x0 + x, 0, field.Across() - 1), std::clamp(z0 + z, 0, field.Along() - 1)) - field.Packed(std::clamp(x0 + ax, 0, field.Across() - 1), std::clamp(z0 + az, 0, field.Along() - 1))) < 0.05f;
				}
				if (fits) step = s;
			}
		}

		const glm::mat3 turn = glm::transpose(glm::inverse(glm::mat3(toModel)));
		const auto vertex = [&](int x, int z, float height) {
			const int px = x0 + x, pz = z0 + z;
			const glm::vec2 p = on.At(px, pz);
			const float own = on.Shown(px, pz);
			// The slope, without what is on the other side of a jump
			const auto side = [&](int dx, int dz) {
				const float h = on.Shown(px + dx, pz + dz);
				return std::abs(on.Bed(px + dx, pz + dz) - on.Bed(px, pz)) > jump && std::abs(h - own) > jump ? own : h;
			};
			const float l = side(-1, 0), r = side(1, 0), b = side(0, -1), f = side(0, 1);
			const glm::vec3 normal = glm::normalize(glm::vec3((l - r) / (2.0f * field.Cell()), 1.0f, (b - f) / (2.0f * field.Cell())));
			Vertex v;
			v.Position = glm::vec3(toModel * glm::vec4(p.x, height, p.y, 1.0f));
			v.Normal = glm::normalize(turn * normal);
			v.TexCoords = v.TexCoords1 = p;
			const glm::vec3 along = glm::normalize(glm::vec3(1.0f, (r - l) / (2.0f * field.Cell()), 0.0f));
			v.Tangent = glm::normalize(glm::mat3(toModel) * along);
			v.Bitangent = glm::cross(v.Normal, v.Tangent);
			v.EntityID = -1;
			const glm::ivec2 in = on.In(px, pz);
			const float round = 0.25f * (on.Shown(px - 3, pz) + on.Shown(px + 3, pz) + on.Shown(px, pz - 3) + on.Shown(px, pz + 3)) - own;
			v.Color = { field.Packed(in.x, in.y), std::min(on.Thick(px, pz), 1.0f), std::clamp(round / 0.15f, 0.0f, 1.0f), on.Edge(px, pz) ? 0.0f : field.Stirred(in.x, in.y) };
			out.Vertices.push_back(v);
			return static_cast<uint32_t>(out.Vertices.size() - 1);
		};

		std::vector<uint32_t> index(shown.size(), UINT32_MAX);
		const auto corner = [&](int x, int z) {
			uint32_t& i = index[static_cast<size_t>(z) * (nx + 1) + x];
			if (i == UINT32_MAX) i = vertex(x, z, at(x, z));
			return i;
		};
		const auto square = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) { out.Indices.insert(out.Indices.end(), { a, c, b, b, c, d }); };
		for (int z = 0; z < nz; z += step) for (int x = 0; x < nx; x += step) {
			bool seen = false;
			for (int dz = 0; dz <= step && !seen; dz++) for (int dx = 0; dx <= step && !seen; dx++) seen = on.Thick(x0 + x + dx, z0 + z + dz) > 1e-3f;
			if (!seen) continue;
			float high, low;
			if (step == 1 && cut(x, z, high, low)) {
				// The higher side ends as if the ground went on, and so does the lower one, into it
				const float middle = 0.5f * (high + low);
				std::array<uint32_t, 4> up{}, down{};
				std::array<bool, 4> isUp{};
				bool upper = false, lower = false;
				for (int k = 0; k < 4; k++) isUp[k] = on.Bed(x0 + x + (k & 1), z0 + z + (k >> 1)) > middle;
				// (as high as the corner beside it that is on that side: the squares next to it do the same, and their edges meet)
				const auto beside = [&](int k, bool wanted, bool ground) {
					float sum = 0.0f;
					int count = 0;
					const auto take = [&](int o) {
						const int cx = x + (o & 1), cz = z + (o >> 1);
						sum += ground ? on.Bed(x0 + cx, z0 + cz) : at(cx, cz);
						count++;
					};
					if (isUp[k ^ 1] == wanted) take(k ^ 1);
					if (isUp[k ^ 2] == wanted) take(k ^ 2);
					if (!count) take(k ^ 3);
					return sum / static_cast<float>(count);
				};
				for (int k = 0; k < 4; k++) {
					const int cx = x + (k & 1), cz = z + (k >> 1);
					const bool isHigh = isUp[k], some = on.Thick(x0 + cx, z0 + cz) > 1e-3f;
					up[k] = isHigh ? corner(cx, cz) : vertex(cx, cz, beside(k, true, true) - kSunk);
					down[k] = isHigh ? vertex(cx, cz, beside(k, false, false)) : corner(cx, cz);
					(isHigh ? upper : lower) |= some;
				}
				if (upper) square(up[0], up[1], up[2], up[3]);
				if (lower) square(down[0], down[1], down[2], down[3]);
				continue;
			}
			if (step == 1 || (x > 0 && z > 0 && x + step < nx && z + step < nz)) {
				square(corner(x, z), corner(x + step, z), corner(x, z + step), corner(x + step, z + step));
				continue;
			}
			// The edges of a tile have all their points, however coarse it is inside: they meet those of the next one, and
			// light that goes through the snow finds no wall between the two
			const uint32_t middle = corner(x + step / 2, z + step / 2);
			uint32_t last = corner(x, z);
			const auto side = [&](int toX, int toZ, int dx, int dz, bool outer) {
				for (int k = outer ? step - 1 : 0; k >= 0; k--) {
					const uint32_t next = corner(toX - dx * k, toZ - dz * k);
					out.Indices.insert(out.Indices.end(), { middle, last, next });
					last = next;
				}
			};
			side(x, z + step, 0, 1, x == 0);
			side(x + step, z + step, 1, 0, z + step == nz);
			side(x + step, z, 0, -1, x + step == nx);
			side(x, z, -1, 0, z == 0);
		}
		if (out.Indices.empty()) { withLumps(); return out; }

		withLumps();
		return out;
	}

	LooseTileMesh BuildLooseFlying(const LooseGrains& grains, int room, const glm::mat4& toModel, bool stones) {
		LooseTileMesh out;
		const auto& all = grains.Flying();
		const glm::mat3 turn = glm::transpose(glm::inverse(glm::mat3(toModel)));
		out.Vertices.reserve(static_cast<size_t>(room) * (stones ? kStoneVertices : kLumpVertices));
		out.Indices.reserve(static_cast<size_t>(room) * kLumpIndices);
		glm::vec3 some(0.0f);
		for (const auto& g : all) if (g.Alive) { some = g.At; break; }
		for (int i = 0; i < room; i++) {
			const bool here = i < static_cast<int>(all.size()) && all[i].Alive;
			static const LooseGrains::Grain none;
			const LooseGrains::Grain& g = here ? all[i] : none;
			PutLump(out, g, here ? g.At : some, toModel, turn, stones, here ? 1.0f : 0.0f);
		}
		return out;
	}

}
