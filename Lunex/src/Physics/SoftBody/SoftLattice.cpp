#include "stpch.h"
#include "SoftLattice.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	namespace {
		constexpr int kFine = 3;      // nodes of the distance field in a cell
		constexpr int kBorder = 3;    // and around the box

		uint64_t KeyOf(const glm::ivec3& c) {
			return (static_cast<uint64_t>(static_cast<uint32_t>(c.x) & 0x1FFFFF)) | (static_cast<uint64_t>(static_cast<uint32_t>(c.y) & 0x1FFFFF) << 21) |
				(static_cast<uint64_t>(static_cast<uint32_t>(c.z) & 0x1FFFFF) << 42);
		}
	}

	glm::vec3 ClosestOnTriangle(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
		// (Ericson, Real-Time Collision Detection, 5.1.5)
		const glm::vec3 ab = b - a, ac = c - a, ap = p - a;
		const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
		if (d1 <= 0.0f && d2 <= 0.0f) return a;
		const glm::vec3 bp = p - b;
		const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
		if (d3 >= 0.0f && d4 <= d3) return b;
		const float vc = d1 * d4 - d3 * d2;
		if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / std::max(d1 - d3, 1e-20f));
		const glm::vec3 cp = p - c;
		const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
		if (d6 >= 0.0f && d5 <= d6) return c;
		const float vb = d5 * d2 - d1 * d6;
		if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / std::max(d2 - d6, 1e-20f));
		const float va = d3 * d6 - d5 * d4;
		if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) return b + (c - b) * ((d4 - d3) / std::max((d4 - d3) + (d5 - d6), 1e-20f));
		const float sum = va + vb + vc;
		if (std::abs(sum) < 1e-30f) return a;
		return a + ab * (vb / sum) + ac * (vc / sum);
	}

	std::array<float, 8> SoftLattice::Weights(const glm::vec3& t) {
		const glm::vec3 s = 1.0f - t;
		return { s.x * s.y * s.z, t.x * s.y * s.z, s.x * t.y * s.z, t.x * t.y * s.z, s.x * s.y * t.z, t.x * s.y * t.z, s.x * t.y * t.z, t.x * t.y * t.z };
	}

	SoftLattice::SoftLattice(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices, int resolution) {
		if (indices.size() < 3) return;
		glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
		for (const glm::vec3& p : positions) { lo = glm::min(lo, p); hi = glm::max(hi, p); }
		const float longest = std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z });
		if (!(longest > 1e-5f) || !std::isfinite(longest)) return;
		// The cells fill its box exactly: a crate has its faces where the cells have theirs
		const glm::vec3 least(longest * 0.02f), middle = (lo + hi) * 0.5f, half = glm::max(hi - lo, least) * 0.5f;
		lo = middle - half; hi = middle + half;
		for (resolution = std::clamp(resolution, 1, 32);; resolution--) {
			m_Counts = glm::max(glm::ivec3(glm::round((hi - lo) * (static_cast<float>(resolution) / longest))), glm::ivec3(1));
			if (resolution == 1 || m_Counts.x * m_Counts.y * m_Counts.z <= kMostCells) break;
		}
		m_Origin = lo;
		CellSize = (hi - lo) / glm::vec3(m_Counts);
		MakeField(positions, indices);

		// The cells with something inside, and how much of each is
		std::vector<float> fill;
		std::vector<int> pointAt(static_cast<size_t>(m_Counts.x + 1) * (m_Counts.y + 1) * (m_Counts.z + 1), -1);
		m_CellAt.assign(static_cast<size_t>(m_Counts.x) * m_Counts.y * m_Counts.z, -1);
		constexpr int kSamples = 4;
		for (int group = 0; group < 8; group++, First[group] = static_cast<uint32_t>(Cells.size()))
		for (int z = group >> 2; z < m_Counts.z; z += 2) for (int y = group >> 1 & 1; y < m_Counts.y; y += 2) for (int x = group & 1; x < m_Counts.x; x += 2) {
			int inside = 0;
			const float skin = 0.3f * std::min({ CellSize.x, CellSize.y, CellSize.z });
			for (int k = 0; k < kSamples * kSamples * kSamples; k++) {
				const glm::vec3 t = (glm::vec3(k % kSamples, k / kSamples % kSamples, k / (kSamples * kSamples)) + 0.5f) / static_cast<float>(kSamples);
				inside += Distance(m_Origin + (glm::vec3(x, y, z) + t) * CellSize) < (Closed ? 0.0f : skin);
			}
			if (!inside) continue;
			std::array<uint32_t, 8> cell;
			for (int c = 0; c < 8; c++) {
				const glm::ivec3 n(x + (c & 1), y + (c >> 1 & 1), z + (c >> 2));
				int& point = pointAt[(static_cast<size_t>(n.z) * (m_Counts.y + 1) + n.y) * (m_Counts.x + 1) + n.x];
				if (point < 0) { point = static_cast<int>(Points.size()); Points.push_back(m_Origin + glm::vec3(n) * CellSize); }
				cell[c] = static_cast<uint32_t>(point);
			}
			m_CellAt[(static_cast<size_t>(z) * m_Counts.y + y) * m_Counts.x + x] = static_cast<int>(Cells.size());
			Cells.push_back(cell);
			fill.push_back(std::max(static_cast<float>(inside) / (kSamples * kSamples * kSamples), 0.15f));

			// Five tetrahedra, mirrored in every other cell so that their diagonals meet
			static constexpr int kEven[5][4] = { { 0, 1, 2, 4 }, { 3, 2, 1, 7 }, { 5, 4, 7, 1 }, { 6, 7, 4, 2 }, { 1, 2, 4, 7 } };
			for (const auto& corners : kEven) {
				SoftTetra tetra;
				// (the mirror image along x: corner ^ 1)
				for (int i = 0; i < 4; i++) tetra.P[i] = cell[(x + y + z) & 1 ? corners[i] ^ 1 : corners[i]];
				const auto edges = [&] { return glm::mat3(Points[tetra.P[1]] - Points[tetra.P[0]], Points[tetra.P[2]] - Points[tetra.P[0]], Points[tetra.P[3]] - Points[tetra.P[0]]); };
				if (glm::determinant(edges()) < 0.0f) std::swap(tetra.P[2], tetra.P[3]);
				const glm::mat3 rest = edges();
				tetra.InverseRest = glm::inverse(rest);
				tetra.Volume = glm::determinant(rest) / 6.0f * fill.back();
				Tetras.push_back(tetra);
				for (int i = 0; i < 4; i++) for (int k = i + 1; k < 4; k++) Edges.emplace_back(std::min(tetra.P[i], tetra.P[k]), std::max(tetra.P[i], tetra.P[k]));
			}
		}
		// (in the order of the cells, that is how they lie in memory)
		{
			std::unordered_set<uint64_t> seen;
			seen.reserve(Edges.size());
			std::erase_if(Edges, [&](const glm::uvec2& e) { return !seen.insert(uint64_t(e.x) << 32 | e.y).second; });
		}

		Share.assign(Points.size(), 0.0f);
		const float cellVolume = CellSize.x * CellSize.y * CellSize.z;
		for (size_t i = 0; i < Cells.size(); i++) {
			Volume += cellVolume * fill[i];
			for (uint32_t p : Cells[i]) Share[p] += cellVolume * fill[i] / 8.0f;
		}
		for (size_t i = 0; i < Points.size(); i++) {
			Share[i] /= std::max(Volume, 1e-20f);
			Center += Points[i] * Share[i];
		}
		ScatterSkin(positions, indices);
	}

	SoftBinding SoftLattice::Bind(const glm::vec3& point) const {
		const glm::vec3 g = (point - m_Origin) / CellSize;
		const glm::ivec3 at = glm::clamp(glm::ivec3(glm::floor(g)), glm::ivec3(0), m_Counts - 1);
		const auto cellAt = [&](const glm::ivec3& c) { return m_CellAt[(static_cast<size_t>(c.z) * m_Counts.y + c.y) * m_Counts.x + c.x]; };
		int best = cellAt(at);
		glm::ivec3 bestAt = at;
		// (a corner of the surface may barely enter a cell that was left out: rings around it, until one is there)
		float nearest = std::numeric_limits<float>::max();
		const int furthest = std::max({ m_Counts.x, m_Counts.y, m_Counts.z });
		for (int ring = 1; best < 0 && ring <= furthest; ring++) {
			const glm::ivec3 from = glm::max(at - ring, glm::ivec3(0)), to = glm::min(at + ring, m_Counts - 1);
			for (int z = from.z; z <= to.z; z++) for (int y = from.y; y <= to.y; y++) for (int x = from.x; x <= to.x; x++) {
				const int cell = cellAt({ x, y, z });
				if (cell < 0) continue;
				const glm::vec3 d = (glm::clamp(g, glm::vec3(x, y, z), glm::vec3(x + 1, y + 1, z + 1)) - g) * CellSize;
				if (const float l = glm::dot(d, d); l < nearest) { nearest = l; best = cell; bestAt = { x, y, z }; }
			}
		}
		return { static_cast<uint32_t>(std::max(best, 0)), g - glm::vec3(bestAt) };
	}

	float SoftLattice::Distance(const glm::vec3& point, glm::vec3* gradient) const {
		if (m_Field.empty()) { if (gradient) *gradient = glm::vec3(0.0f, 1.0f, 0.0f); return 1.0f; }
		const glm::vec3 last = glm::vec3(m_FieldNodes - 1), raw = (point - m_FieldOrigin) / m_FieldStep;
		const glm::vec3 g = glm::clamp(raw, glm::vec3(0.0f), last);
		const glm::ivec3 c = glm::min(glm::ivec3(g), m_FieldNodes - 2);
		const glm::vec3 t = g - glm::vec3(c);
		float v[8];
		for (int i = 0; i < 8; i++) v[i] = m_Field[(static_cast<size_t>(c.z + (i >> 2)) * m_FieldNodes.y + c.y + (i >> 1 & 1)) * m_FieldNodes.x + c.x + (i & 1)];
		const auto mix = [](float a, float b, float s) { return a + (b - a) * s; };
		const float y0 = mix(mix(v[0], v[1], t.x), mix(v[2], v[3], t.x), t.y), y1 = mix(mix(v[4], v[5], t.x), mix(v[6], v[7], t.x), t.y);
		if (gradient) {
			gradient->x = mix(mix(v[1] - v[0], v[3] - v[2], t.y), mix(v[5] - v[4], v[7] - v[6], t.y), t.z) / m_FieldStep.x;
			gradient->y = mix(mix(v[2] - v[0], v[3] - v[1], t.x), mix(v[6] - v[4], v[7] - v[5], t.x), t.z) / m_FieldStep.y;
			gradient->z = (y1 - y0) / m_FieldStep.z;
		}
		// (outside of the grid: at least as far as the grid is)
		return mix(y0, y1, t.z) + glm::length((raw - g) * m_FieldStep);
	}

	void SoftLattice::Surface(const glm::vec3& point, glm::vec3& at, glm::vec3& normal) const {
		glm::vec3 slope;
		const float side = Distance(point, &slope);
		at = point; normal = glm::vec3(0.0f, 1.0f, 0.0f);
		if (m_Field.empty()) return;
		const glm::ivec3 c = glm::clamp(glm::ivec3(glm::floor((point - m_FieldOrigin) / m_FieldStep)), glm::ivec3(0), m_FieldNodes - 2);
		float best = std::numeric_limits<float>::max();
		int chosen = -1, seen[8];
		for (int i = 0; i < 8; i++) {
			seen[i] = m_Nearest[(static_cast<size_t>(c.z + (i >> 2)) * m_FieldNodes.y + c.y + (i >> 1 & 1)) * m_FieldNodes.x + c.x + (i & 1)];
			if (seen[i] < 0 || std::find(seen, seen + i, seen[i]) != seen + i) continue;
			const glm::vec3* t = &m_Corners[static_cast<size_t>(seen[i]) * 3];
			const glm::vec3 q = ClosestOnTriangle(point, t[0], t[1], t[2]);
			if (const float d = glm::distance(point, q); d < best) { best = d; at = q; chosen = seen[i]; }
		}
		if (chosen < 0) return;
		const glm::vec3* t = &m_Corners[static_cast<size_t>(chosen) * 3];
		// On its face, the normal of the face (the triangles may be wound either way); past an edge, away from it
		const glm::vec3 across = glm::cross(t[1] - t[0], t[2] - t[0]), away = point - at;
		const float size = glm::length(across);
		normal = size > 1e-20f ? across / size : glm::vec3(0.0f, 1.0f, 0.0f);
		if (glm::dot(normal, slope) < 0.0f) normal = -normal;
		if (side > 0.0f && best > 1e-5f && std::abs(glm::dot(normal, away)) < 0.999f * best) normal = away / best;
	}

	void SoftLattice::MakeField(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices) {
		m_FieldStep = CellSize / static_cast<float>(kFine);
		m_FieldOrigin = m_Origin - m_FieldStep * static_cast<float>(kBorder);
		m_FieldNodes = m_Counts * kFine + 1 + 2 * kBorder;
		const glm::ivec3 n = m_FieldNodes;
		const size_t count = static_cast<size_t>(n.x) * n.y * n.z;
		const auto indexOf = [n](int x, int y, int z) { return (static_cast<size_t>(z) * n.y + y) * n.x + x; };
		const auto placeOf = [&](int x, int y, int z) { return m_FieldOrigin + glm::vec3(x, y, z) * m_FieldStep; };
		const int triangles = static_cast<int>(indices.size() / 3);
		const auto distanceTo = [&](int triangle, const glm::vec3& p) {
			return glm::distance(p, ClosestOnTriangle(p, positions[indices[triangle * 3]], positions[indices[triangle * 3 + 1]], positions[indices[triangle * 3 + 2]]));
		};

		// Exact around each triangle; the rest take the triangle of a neighbour, in sweeps (Bridson's level sets)
		m_Field.assign(count, std::numeric_limits<float>::max());
		std::vector<int>& nearest = m_Nearest;
		nearest.assign(count, -1);
		m_Corners.clear();
		for (uint32_t i : indices) m_Corners.push_back(positions[i]);
		m_Corners.resize(static_cast<size_t>(triangles) * 3);
		// How many times a line along each axis crosses the surface before the node: odd is inside. Two axes out of three
		std::array<std::vector<uint8_t>, 3> crossings;
		for (auto& c : crossings) c.assign(count, 0);
		for (int t = 0; t < triangles; t++) {
			glm::vec3 v[3];
			for (int i = 0; i < 3; i++) v[i] = (positions[indices[t * 3 + i]] - m_FieldOrigin) / m_FieldStep;
			const glm::vec3 lo = glm::min(glm::min(v[0], v[1]), v[2]), hi = glm::max(glm::max(v[0], v[1]), v[2]);
			const glm::ivec3 from = glm::clamp(glm::ivec3(glm::floor(lo)) - 1, glm::ivec3(0), n - 1), to = glm::clamp(glm::ivec3(glm::ceil(hi)) + 1, glm::ivec3(0), n - 1);
			for (int z = from.z; z <= to.z; z++) for (int y = from.y; y <= to.y; y++) for (int x = from.x; x <= to.x; x++) {
				const size_t i = indexOf(x, y, z);
				if (const float d = distanceTo(t, placeOf(x, y, z)); d < m_Field[i]) { m_Field[i] = d; nearest[i] = t; }
			}
			for (int axis = 0; axis < 3; axis++) {
				const int a = (axis + 1) % 3, b = (axis + 2) % 3;
				// (a little aside: lines through the vertices of tidy meshes would count twice)
				const glm::dvec2 aside(0.001237, 0.000713);
				const auto flat = [&](int i) { return glm::dvec2(v[i][a], v[i][b]); };
				const glm::dvec2 p0 = flat(0), p1 = flat(1), p2 = flat(2);
				const double area = (p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x);
				if (std::abs(area) < 1e-14) continue;
				for (int j = std::max(static_cast<int>(std::floor(lo[b])), 0); j <= std::min(static_cast<int>(std::ceil(hi[b])), n[b] - 1); j++)
					for (int i = std::max(static_cast<int>(std::floor(lo[a])), 0); i <= std::min(static_cast<int>(std::ceil(hi[a])), n[a] - 1); i++) {
						const glm::dvec2 q = glm::dvec2(i, j) + aside;
						const double w1 = ((q.x - p0.x) * (p2.y - p0.y) - (q.y - p0.y) * (p2.x - p0.x)) / area;
						const double w2 = ((p1.x - p0.x) * (q.y - p0.y) - (p1.y - p0.y) * (q.x - p0.x)) / area;
						if (w1 < 0.0 || w2 < 0.0 || w1 + w2 >= 1.0) continue;
						const double at = v[0][axis] + w1 * (v[1][axis] - v[0][axis]) + w2 * (v[2][axis] - v[0][axis]);
						glm::ivec3 node;
						node[a] = i; node[b] = j;
						node[axis] = static_cast<int>(std::ceil(at));
						if (node[axis] < 0) node[axis] = 0;
						if (node[axis] < n[axis]) crossings[axis][indexOf(node.x, node.y, node.z)] ^= 1;
					}
			}
		}
		for (int pass = 0; pass < 16; pass++) {
			const int sx = pass & 1 ? -1 : 1, sy = pass & 2 ? -1 : 1, sz = pass & 4 ? -1 : 1;
			for (int k = 0; k < n.z; k++) for (int j = 0; j < n.y; j++) for (int i = 0; i < n.x; i++) {
				const int x = sx > 0 ? i : n.x - 1 - i, y = sy > 0 ? j : n.y - 1 - j, z = sz > 0 ? k : n.z - 1 - k;
				const size_t here = indexOf(x, y, z);
				const auto take = [&](int ox, int oy, int oz) {
					if (ox < 0 || oy < 0 || oz < 0 || ox >= n.x || oy >= n.y || oz >= n.z) return;
					const int t = nearest[indexOf(ox, oy, oz)];
					if (t < 0 || t == nearest[here]) return;
					if (const float d = distanceTo(t, placeOf(x, y, z)); d < m_Field[here]) { m_Field[here] = d; nearest[here] = t; }
				};
				take(x - sx, y, z); take(x, y - sy, z); take(x, y, z - sz);
			}
		}

		std::array<std::vector<uint8_t>, 3> inside;
		size_t leaks = 0, lines = 0;
		for (int axis = 0; axis < 3; axis++) {
			inside[axis].assign(count, 0);
			const int a = (axis + 1) % 3, b = (axis + 2) % 3;
			for (int j = 0; j < n[b]; j++) for (int i = 0; i < n[a]; i++) {
				uint8_t in = 0, any = 0;
				glm::ivec3 node;
				node[a] = i; node[b] = j;
				for (node[axis] = 0; node[axis] < n[axis]; node[axis]++) {
					const size_t at = indexOf(node.x, node.y, node.z);
					in ^= crossings[axis][at];
					any |= crossings[axis][at];
					inside[axis][at] = in;
				}
				lines += any;
				leaks += in;   // (the last node is out of its box: a line that ends inside went through a hole)
			}
		}
		Closed = lines > 0 && leaks * 20 <= lines;
		if (Closed) for (size_t i = 0; i < count; i++) if (inside[0][i] + inside[1][i] + inside[2][i] >= 2) m_Field[i] = -m_Field[i];
	}

	void SoftLattice::ScatterSkin(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices) {
		if (Cells.empty()) return;
		SkinSpacing = 0.5f * std::cbrt(CellSize.x * CellSize.y * CellSize.z);
		std::unordered_map<uint64_t, std::vector<glm::vec3>> taken;
		const auto add = [&](const glm::vec3& p, float apart) {
			const glm::ivec3 at(glm::floor((p - m_Origin) / SkinSpacing));
			for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
				const auto it = taken.find(KeyOf(at + glm::ivec3(x, y, z)));
				if (it == taken.end()) continue;
				for (const glm::vec3& other : it->second) if (glm::distance(p, other) < apart) return;
			}
			taken[KeyOf(at)].push_back(p);
			Skin.push_back(Bind(p));
		};
		// Its vertices first: they are its corners. Then the corners of the cells that lie on it: between points of the
		// skin they would sink on their own. Then the faces that are larger than the gaps
		for (uint32_t i : indices) add(positions[i], SkinSpacing * 0.8f);
		for (const glm::vec3& p : Points) if (std::abs(Distance(p)) < SkinSpacing * 0.02f) add(p, SkinSpacing * 0.4f);
		for (size_t t = 0; t + 2 < indices.size(); t += 3) {
			const glm::vec3 a = positions[indices[t]], b = positions[indices[t + 1]], c = positions[indices[t + 2]];
			const float side = std::max({ glm::distance(a, b), glm::distance(b, c), glm::distance(c, a) });
			const int steps = std::min(static_cast<int>(side / (SkinSpacing * 0.5f)), 256);
			for (int i = 0; i <= steps; i++) for (int j = 0; i + j <= steps && steps > 0; j++)
				add(a + (b - a) * (static_cast<float>(i) / steps) + (c - a) * (static_cast<float>(j) / steps), SkinSpacing * 0.8f);
		}
	}

}
