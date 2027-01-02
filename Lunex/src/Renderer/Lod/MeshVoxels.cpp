#include "stpch.h"
#include "MeshVoxels.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr int kMostLevels = 12;
		constexpr float kError = 0.7f;               // of its size, what a voxel is wrong: 1 pixel allowed = voxels of 0.7 to 1.4
		constexpr float kSamplesPerFace = 2.0f;      // points taken of a surface, for each side of a voxel it covers

		uint64_t Spread(uint64_t v) {                // two zeros after each of its 21 bits
			v &= 0x1FFFFF;
			v = (v | v << 32) & 0x1F00000000FFFFull; v = (v | v << 16) & 0x1F0000FF0000FFull; v = (v | v << 8) & 0x100F00F00F00F00Full;
			v = (v | v << 4) & 0x10C30C30C30C30C3ull; return (v | v << 2) & 0x1249249249249249ull;
		}
		uint32_t Gather(uint64_t v) {
			v &= 0x1249249249249249ull;
			v = (v | v >> 2) & 0x10C30C30C30C30C3ull; v = (v | v >> 4) & 0x100F00F00F00F00Full; v = (v | v >> 8) & 0x1F0000FF0000FFull;
			v = (v | v >> 16) & 0x1F00000000FFFFull; return static_cast<uint32_t>((v | v >> 32) & 0x1FFFFF);
		}
		// Neighbours in space are neighbours in the list, and three bits less is the one that holds it
		uint64_t Morton(const glm::uvec3& p) { return Spread(p.x) | Spread(p.y) << 1 | Spread(p.z) << 2; }
		glm::uvec3 Place(uint64_t key) { return { Gather(key), Gather(key >> 1), Gather(key >> 2) }; }

		float Chance(uint64_t v) {
			v ^= v >> 33; v *= 0xFF51AFD7ED558CCDull; v ^= v >> 33; v *= 0xC4CEB9FE1A85EC53ull; v ^= v >> 33;
			return static_cast<float>(v >> 40) / 16777216.0f;
		}

		uint32_t PackNormal(const glm::vec3& normal) {   // = OctDecode (shaders/vulkan/shared/octahedral.glsl)
			const float l = std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z);
			const glm::vec3 n = l > 1e-12f ? normal / l : glm::vec3(0, 1, 0);
			glm::vec2 e(n.x, n.y);
			if (n.z < 0.0f) e = (1.0f - glm::abs(glm::vec2(n.y, n.x))) * glm::vec2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f);
			return glm::packSnorm2x16(e);
		}

		// `Key`: Morton code of its place in the grid of its level. `Pick`: the point of the surface it keeps
		struct Voxel { uint64_t Key = 0; float Area = 0.0f, Sway = 0.0f; MeshVoxel Pick; };
		struct Box {
			glm::vec3 Min{ FLT_MAX }, Max{ -FLT_MAX };
			void Add(const glm::vec3& p) { Min = glm::min(Min, p); Max = glm::max(Max, p); }
			glm::vec4 Sphere() const { return Min.x > Max.x ? glm::vec4(0.0f) : glm::vec4((Min + Max) * 0.5f, glm::length(Max - Min) * 0.5f); }
		};
		struct Cell { uint64_t Key = 0; Box Around; glm::vec4 Sphere{ 0.0f }; std::vector<Voxel> Voxels; };

		// The voxels of the same place into one: what it keeps is of one of them, with the odds of how much each has
		void Merge(std::vector<Voxel>& voxels, uint64_t salt) {
			std::stable_sort(voxels.begin(), voxels.end(), [](const Voxel& a, const Voxel& b) { return a.Key < b.Key; });
			size_t kept = 0;
			for (size_t i = 0; i < voxels.size(); i++) {
				if (kept == 0 || voxels[kept - 1].Key != voxels[i].Key) { voxels[kept++] = voxels[i]; continue; }
				Voxel& v = voxels[kept - 1];
				const float all = v.Area + voxels[i].Area;
				if (Chance(v.Key * 31 + i + salt) * all < voxels[i].Area) v.Pick = voxels[i].Pick;
				if (all > 0.0f) v.Sway += (voxels[i].Sway - v.Sway) * (voxels[i].Area / all);
				v.Area = all;
			}
			voxels.resize(kept);
		}

		struct Sampler {
			const FoliageSource& From;
			glm::vec3 Origin;
			float Size;

			glm::vec3 Point(uint32_t i) const { return From.Mesh.Positions[i]; }
			void Take(uint32_t triangle, std::vector<Voxel>& out) const {
				const LodSource& m = From.Mesh;
				const uint32_t* i = &m.Indices[static_cast<size_t>(triangle) * 3];
				const glm::vec3 a = Point(i[0]), b = Point(i[1]) - a, c = Point(i[2]) - a;
				const float area = 0.5f * glm::length(glm::cross(b, c));
				if (!(area > 0.0f)) return;
				const int count = static_cast<int>(std::clamp(std::ceil(area / (Size * Size) * kSamplesPerFace), 1.0f, 4096.0f));
				const float shift = Chance(triangle);
				for (int n = 0; n < count; n++) {
					const float x = std::sqrt((static_cast<float>(n) + (count > 1 ? 0.5f : Chance(triangle + 0x9E37ull))) / static_cast<float>(count)), y = glm::fract(shift + static_cast<float>(n) * 0.61803399f);
					const float v = x * (1.0f - y), w = x * y, u = 1.0f - v - w;
					Voxel one;
					one.Key = Morton(glm::uvec3(glm::max((a + b * v + c * w - Origin) / Size, glm::vec3(0.0f))));
					one.Area = area / static_cast<float>(count);
					one.Pick.Normal = PackNormal(m.Normals.empty() ? glm::cross(b, c) : m.Normals[i[0]] * u + m.Normals[i[1]] * v + m.Normals[i[2]] * w);
					if (!m.UVs.empty()) one.Pick.UV = glm::packHalf2x16(m.UVs[i[0]] * u + m.UVs[i[1]] * v + m.UVs[i[2]] * w);
					if (!From.UV1s.empty()) one.Pick.UV1 = glm::packHalf2x16(From.UV1s[i[0]] * u + From.UV1s[i[1]] * v + From.UV1s[i[2]] * w);
					const glm::vec4 color = From.Colors.empty() ? glm::vec4(1.0f) : From.Colors[i[0]] * u + From.Colors[i[1]] * v + From.Colors[i[2]] * w;
					one.Pick.Color[0] = glm::packHalf2x16({ color.r, color.g });
					one.Pick.Color[1] = glm::packHalf2x16({ color.b, color.a });
					one.Sway = color.r;
					out.push_back(one);
				}
			}
		};

		// The triangles of a list by the cell their middle is in
		std::vector<std::pair<uint64_t, uint32_t>> ByCell(const LodSource& mesh, const std::vector<uint32_t>& indices, const glm::vec3& origin, float cell) {
			std::vector<std::pair<uint64_t, uint32_t>> out(indices.size() / 3);
			for (size_t t = 0; t < out.size(); t++) {
				const glm::vec3 middle = (mesh.Positions[indices[t * 3]] + mesh.Positions[indices[t * 3 + 1]] + mesh.Positions[indices[t * 3 + 2]]) / 3.0f;
				out[t] = { Morton(glm::uvec3(glm::max((middle - origin) / cell, glm::vec3(0.0f)))), static_cast<uint32_t>(t) };
			}
			std::sort(out.begin(), out.end());
			return out;
		}

		// (all the clusters of a cell and level say the same: they change together)
		struct Change { glm::vec4 Own, Coarser; float OwnError, CoarserError; };

		void AddTriangles(MeshClusters& out, const LodSource& mesh, const std::vector<uint32_t>& indices, const std::pair<uint64_t, uint32_t>* first, size_t count, const Change& change) {
			for (size_t at = 0; at < count; at += kClusterTriangles) {
				MeshCluster c;
				Box box;
				c.FirstIndex = static_cast<uint32_t>(out.Indices.size());
				for (size_t t = at; t < std::min(at + kClusterTriangles, count); t++)
					for (int k = 0; k < 3; k++) { const uint32_t i = indices[static_cast<size_t>(first[t].second) * 3 + k]; out.Indices.push_back(i); box.Add(mesh.Positions[i]); }
				c.IndexCount = static_cast<uint32_t>(out.Indices.size()) - c.FirstIndex;
				c.Bounds = box.Sphere();
				c.Own = change.Own; c.Coarser = change.Coarser; c.OwnError = change.OwnError; c.CoarserError = change.CoarserError;
				out.Clusters.push_back(c);
			}
		}

		void AddBricks(MeshClusters& out, const std::vector<Voxel>& voxels, const glm::vec3& origin, float size, float cover, int level, const Change& change) {
			// A cube is seen as 1.5 of its sides by who looks around and a sheet as half of its area: 3 when leaves are
			// loose in it. Smaller voxels share a leaf, and hide behind each other (Lunex-Tests MeshVoxels: the light through)
			const float sides = std::min(2.1f + 0.27f * static_cast<float>(level), 3.0f);
			MeshCluster c;
			Box box;
			uint32_t bricks = 0;
			float sway = 0.0f;
			const auto close = [&] {
				if (bricks == 0) return;
				c.IndexCount = bricks * 6;
				c.Bounds = box.Sphere();
				c.Own = change.Own; c.Coarser = change.Coarser; c.OwnError = change.OwnError; c.CoarserError = change.CoarserError;
				out.Clusters.push_back(c);
				bricks = 0;
				box = {};
			};
			for (size_t i = 0; i < voxels.size();) {
				VoxelBrick brick;
				const uint64_t key = voxels[i].Key >> 6;
				brick.Min = origin + glm::vec3(Place(key)) * (size * 4.0f);
				brick.Size = size;
				brick.First = static_cast<uint32_t>(out.Voxels.size());
				const MeshVoxel* pick[64]{};
				sway = 0.0f;
				int count = 0;
				for (; i < voxels.size() && voxels[i].Key >> 6 == key; i++) {
					const float there = 1.0f - std::exp(-voxels[i].Area * cover / (sides * size * size));
					if (Chance(voxels[i].Key * 0x9E3779B97F4A7C15ull + static_cast<uint64_t>(level)) >= there) continue;
					const glm::uvec3 p = Place(voxels[i].Key & 63);
					const uint32_t bit = p.x + p.y * 4 + p.z * 16;
					brick.Mask[bit >> 5] |= 1u << (bit & 31);
					pick[bit] = &voxels[i].Pick;
					sway += voxels[i].Sway;
					count++;
				}
				if (count == 0) continue;
				for (const MeshVoxel* v : pick) if (v) out.Voxels.push_back(*v);
				brick.Sway = sway / static_cast<float>(count);
				if (bricks == 0) c.FirstIndex = static_cast<uint32_t>(out.Indices.size());
				const uint32_t corner = static_cast<uint32_t>(out.Bricks.size()) * 4;
				out.Indices.insert(out.Indices.end(), { corner, corner + 1, corner + 2, corner + 2, corner + 1, corner + 3 });
				out.Bricks.push_back(brick);
				box.Add(brick.Min); box.Add(brick.Min + size * 4.0f);
				if (++bricks == kClusterBricks) close();
			}
			close();
		}

		glm::vec3 UnpackNormal(uint32_t packed) {
			const glm::vec2 e = glm::unpackSnorm2x16(packed);
			glm::vec3 n(e, 1.0f - std::abs(e.x) - std::abs(e.y));
			if (n.z < 0.0f) { const glm::vec2 turned = (1.0f - glm::abs(glm::vec2(n.y, n.x))) * glm::vec2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f); n.x = turned.x; n.y = turned.y; }
			return glm::normalize(n);
		}
	}

	std::vector<VoxelLevel> LevelsOfVoxels(const MeshClusters& m) {
		std::vector<VoxelLevel> levels;
		for (size_t i = m.TriangleClusters; i < m.Clusters.size(); i++) {
			const MeshCluster& c = m.Clusters[i];
			const uint32_t brick = m.Indices[c.FirstIndex] / 4;
			if (levels.empty() || levels.back().Size != m.Bricks[brick].Size) levels.push_back({ brick, 0, c.FirstIndex, 0, m.Bricks[brick].Size, c.OwnError });
			levels.back().Bricks += c.IndexCount / 6;
		}
		for (VoxelLevel& level : levels) {
			const size_t end = size_t{ level.FirstBrick } + level.Bricks;
			level.Voxels = (end < m.Bricks.size() ? m.Bricks[end].First : static_cast<uint32_t>(m.Voxels.size())) - m.Bricks[level.FirstBrick].First;
		}
		return levels;
	}

	std::vector<Vertex> VoxelTriangles(const std::vector<VoxelBrick>& bricks, const std::vector<MeshVoxel>& voxels, const VoxelLevel& level) {
		// A cube covers 1.5 of its sides on average, a triangle half of its area
		const float reach = level.Size * std::sqrt(4.0f / std::sqrt(3.0f));   // from its middle to a corner: an area of 3
		std::vector<Vertex> out;
		out.reserve(size_t{ level.Voxels } * 3);
		for (size_t b = level.FirstBrick; b < size_t{ level.FirstBrick } + level.Bricks; b++) {
			const VoxelBrick& brick = bricks[b];
			uint32_t at = brick.First;
			for (int bit = 0; bit < 64; bit++) {
				if (!(brick.Mask[bit >> 5] >> (bit & 31) & 1)) continue;
				const MeshVoxel& voxel = voxels[at];
				const glm::vec3 middle = brick.Min + (glm::vec3(bit & 3, bit >> 2 & 3, bit >> 4) + 0.5f) * brick.Size;
				Vertex v;
				v.Normal = UnpackNormal(voxel.Normal);
				const glm::vec3 side = glm::normalize(glm::cross(v.Normal, std::abs(v.Normal.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0))), other = glm::cross(v.Normal, side);
				v.Tangent = side; v.Bitangent = other;
				v.TexCoords = glm::unpackHalf2x16(voxel.UV);
				v.TexCoords1 = glm::unpackHalf2x16(voxel.UV1);
				v.Color = glm::vec4(glm::unpackHalf2x16(voxel.Color[0]), glm::unpackHalf2x16(voxel.Color[1]));
				const float turn = Chance(at) * 2.0943951f;
				for (int k = 0; k < 3; k++) {
					const float angle = turn + static_cast<float>(k) * 2.0943951f;
					v.Position = middle + (side * std::cos(angle) + other * std::sin(angle)) * reach;
					out.push_back(v);
				}
				at++;
			}
		}
		return out;
	}

	MeshClusters BuildVoxelClusters(const FoliageSource& source, size_t least) {
		MeshClusters out;
		const LodSource& mesh = source.Mesh;
		const size_t vertices = mesh.Positions.size(), triangles = mesh.Indices.size() / 3;
		if (triangles < least || vertices == 0) return out;
		for (const std::vector<uint32_t>* list : { &mesh.Indices, &source.Middle }) for (uint32_t i : *list) if (i >= vertices) return out;
		if ((!mesh.Normals.empty() && mesh.Normals.size() != vertices) || (!mesh.UVs.empty() && mesh.UVs.size() != vertices)
			|| (!source.UV1s.empty() && source.UV1s.size() != vertices) || (!source.Colors.empty() && source.Colors.size() != vertices)) return out;

		Box all;
		double area = 0.0;
		for (size_t t = 0; t < triangles; t++) {
			const glm::vec3& a = mesh.Positions[mesh.Indices[t * 3]], &b = mesh.Positions[mesh.Indices[t * 3 + 1]], &c = mesh.Positions[mesh.Indices[t * 3 + 2]];
			all.Add(a); all.Add(b); all.Add(c);
			area += 0.5 * glm::length(glm::cross(b - a, c - a));
		}
		const glm::vec3 extent = all.Max - all.Min;
		const float widest = std::max({ extent.x, extent.y, extent.z });
		if (!(widest > 0.0f) || !(area > 0.0) || !std::isfinite(widest)) return out;
		float size = source.Of.Voxel > 0.0f ? source.Of.Voxel : 0.35f * static_cast<float>(std::sqrt(2.0 * area / static_cast<double>(triangles)));
		size = std::max(size, widest / 4096.0f);
		const float cover = std::clamp(source.Of.Cover, 0.01f, 1.0f), wrong = kError * std::clamp(source.Of.Fine, 0.25f, 4.0f);

		// ---- The cells of the smallest voxels, with the triangles in each ----
		const auto fine = ByCell(mesh, mesh.Indices, all.Min, size * kCellVoxels), middle = ByCell(mesh, source.Middle, all.Min, size * kCellVoxels);
		struct Range { size_t First = 0, Count = 0, MiddleFirst = 0, MiddleCount = 0; };
		std::vector<Cell> cells;
		std::vector<Range> ranges;
		const Sampler sampler{ source, all.Min, size };
		for (size_t f = 0, m = 0; f < fine.size() || m < middle.size();) {
			Cell cell;
			Range r{ f, 0, m, 0 };
			cell.Key = std::min(f < fine.size() ? fine[f].first : UINT64_MAX, m < middle.size() ? middle[m].first : UINT64_MAX);
			for (; f < fine.size() && fine[f].first == cell.Key; f++) {
				sampler.Take(fine[f].second, cell.Voxels);
				for (int k = 0; k < 3; k++) cell.Around.Add(mesh.Positions[mesh.Indices[static_cast<size_t>(fine[f].second) * 3 + k]]);
			}
			for (; m < middle.size() && middle[m].first == cell.Key; m++) for (int k = 0; k < 3; k++) cell.Around.Add(mesh.Positions[source.Middle[static_cast<size_t>(middle[m].second) * 3 + k]]);
			r.Count = f - r.First; r.MiddleCount = m - r.MiddleFirst;
			Merge(cell.Voxels, 1);
			cell.Around.Min -= size; cell.Around.Max += size;
			cell.Sphere = cell.Around.Sphere();
			cells.push_back(std::move(cell));
			ranges.push_back(r);
		}

		const bool between = !source.Middle.empty() && source.MiddleError > 0.0f && source.MiddleError < size * wrong;
		for (size_t i = 0; i < cells.size(); i++) AddTriangles(out, mesh, mesh.Indices, fine.data() + ranges[i].First, ranges[i].Count, { cells[i].Sphere, cells[i].Sphere, 0.0f, between ? source.MiddleError : size * wrong });
		out.FinestCount = static_cast<uint32_t>(out.Clusters.size());
		if (between) for (size_t i = 0; i < cells.size(); i++) AddTriangles(out, mesh, source.Middle, middle.data() + ranges[i].MiddleFirst, ranges[i].MiddleCount, { cells[i].Sphere, cells[i].Sphere, source.MiddleError, size * wrong });
		out.TriangleClusters = static_cast<uint32_t>(out.Clusters.size());
		out.Levels = between ? 2 : 1;

		// ---- Bricks, twice as large each time, until one cell holds everything ----
		for (int level = 0; level < kMostLevels; level++, size *= 2.0f) {
			std::vector<Cell> next;
			std::vector<size_t> in(cells.size());
			const bool last = cells.size() == 1 || level + 1 == kMostLevels;
			for (size_t i = 0; !last && i < cells.size(); i++) {
				if (next.empty() || next.back().Key != cells[i].Key >> 3) { next.emplace_back(); next.back().Key = cells[i].Key >> 3; }
				Cell& to = next.back();
				in[i] = next.size() - 1;
				// (around the spheres of what it replaces: seen from anywhere it is no farther than they are)
				to.Around.Add(glm::vec3(cells[i].Sphere) - cells[i].Sphere.w - size * 2.0f);
				to.Around.Add(glm::vec3(cells[i].Sphere) + cells[i].Sphere.w + size * 2.0f);
				for (Voxel v : cells[i].Voxels) { v.Key >>= 3; to.Voxels.push_back(v); }
			}
			for (Cell& cell : next) { Merge(cell.Voxels, static_cast<uint64_t>(level) + 2); cell.Sphere = cell.Around.Sphere(); }
			for (size_t i = 0; i < cells.size(); i++)
				AddBricks(out, cells[i].Voxels, all.Min, size, cover, level, last ? Change{ cells[i].Sphere, cells[i].Sphere, size * wrong, FLT_MAX } : Change{ cells[i].Sphere, next[in[i]].Sphere, size * wrong, size * 2.0f * wrong });
			out.Levels++;
			if (last) break;
			cells = std::move(next);
		}
		return out;
	}

}
