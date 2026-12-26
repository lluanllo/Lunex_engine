#include "stpch.h"
#include "LooseMesh.h"

#include "LooseField.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kSunk = 0.02f;               // metres under the ground where there is no material
		constexpr float kFlat = 0.0015f;             // metres that a coarser mesh may be wrong by
		constexpr float kSkirt = 0.03f;              // metres that hang from the edge of each tile, so that no gap is seen

		// The corners of the mesh are the middles of the cells, and one more all round at the edge of the field
		struct Lattice {
			const LooseField& F;
			int Width, Height;

			explicit Lattice(const LooseField& field) : F(field), Width(field.Across()), Height(field.Along()) {}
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
				return Bed(x, z) + thick - kSunk * (1.0f - k * k * (3.0f - 2.0f * k));
			}
		};
	}

	LooseTileMesh BuildLooseTile(const LooseField& field, int tile, const glm::mat4& toModel) {
		LooseTileMesh out;
		constexpr int kTile = LooseField::kTile;
		const Lattice on(field);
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
		if (!any) return out;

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
			v.Color = { field.Packed(in.x, in.y), std::min(on.Thick(px, pz), 1.0f), std::clamp(round / 0.15f, 0.0f, 1.0f), 1.0f };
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
			square(corner(x, z), corner(x + step, z), corner(x, z + step), corner(x + step, z + step));
		}
		if (out.Indices.empty()) return out;

		const auto hang = [&](int x, int z, int ox, int oz) {
			const uint32_t a = index[static_cast<size_t>(z) * (nx + 1) + x], b = index[static_cast<size_t>(oz) * (nx + 1) + ox];
			if (a == UINT32_MAX || b == UINT32_MAX || std::abs(at(x, z) - at(ox, oz)) > jump) return;
			const uint32_t c = vertex(x, z, at(x, z) - kSkirt), d = vertex(ox, oz, at(ox, oz) - kSkirt);
			out.Vertices[c].Normal = out.Vertices[a].Normal;
			out.Vertices[d].Normal = out.Vertices[b].Normal;
			out.Indices.insert(out.Indices.end(), { a, b, c, b, d, c, a, c, b, b, c, d });   // (seen from both sides)
		};
		for (int x = 0; x < nx; x += step) { hang(x, 0, x + step, 0); hang(x, nz, x + step, nz); }
		for (int z = 0; z < nz; z += step) { hang(0, z, 0, z + step); hang(nx, z, nx, z + step); }
		return out;
	}

}
