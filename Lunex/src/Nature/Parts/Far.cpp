#include "stpch.h"
#include "Pieces.h"
#include "Nature/Scan.h"

#include <algorithm>
#include <cmath>

// How a crown is seen from far: fewer pieces, each one larger, so that all together cover the same. (Simplifying their
// triangles would leave a tree without leaves: every one of them is loose)

namespace Lunex::Nature {

	namespace {
		constexpr size_t kMany = 30, kFew = 14;   // pieces: with less there is no crown; no level has less

		struct Level { float Kept, Error; };      // Error: of the size of a piece as it is there

		void Triangle(std::vector<uint32_t>& to, uint32_t a, uint32_t b, uint32_t c) { to.insert(to.end(), { a, b, c }); }

		// What the vertices of a piece have in common
		struct Common { glm::vec3 Normal{ 0.0f }; glm::vec4 Color{ 0.0f }; float Random = 0.0f, Flutter = 0.0f, Area = 0.0f; };
		Common CommonOf(const Surface& s, const Piece& piece) {
			Common c;
			float count = 0.0f;
			for (size_t i = piece.FirstIndex; i + 2 < piece.FirstIndex + piece.IndexCount; i += 3) {
				const Vertex* v[3];
				for (int k = 0; k < 3; k++) {
					v[k] = &s.Vertices[s.Indices[i + k]];
					c.Normal += v[k]->Normal; c.Color += v[k]->Color; count++;
					if (std::abs(v[k]->Color.b) > std::abs(c.Flutter)) c.Flutter = v[k]->Color.b;
				}
				c.Area += 0.5f * glm::length(glm::cross(v[1]->Position - v[0]->Position, v[2]->Position - v[0]->Position));
			}
			c.Color /= std::max(count, 1.0f);
			c.Random = s.Vertices[s.Indices[piece.FirstIndex]].TexCoords1.x;
			return c;
		}

		// A sheet of two or four triangles. `grow`: how much larger than it is
		void Leaf(Surface& s, const Part& part, const Piece& piece, const Common& c, float grow) {
			const Station middle = piece.At((piece.T0 + piece.T1) * 0.5f);
			const auto at = [&](const glm::vec3& p) { return middle.Position + (p - middle.Position) * grow; };
			const glm::vec3 base = at(piece.Line.front().Position), tip = at(piece.Line.back().Position), normal = Unit(c.Normal);
			std::vector<uint32_t>& to = s.Far.Indices;
			// (one of a photograph keeps its outline while it can be told, and then the middle of its picture)
			const std::shared_ptr<const Scan> scan = FindScan(part.Scan);
			const Cut* cut = scan && !scan->Cuts.empty() ? &scan->Cuts[std::min(static_cast<size_t>(Chance(piece.Key, 3011) * scan->Cuts.size()), scan->Cuts.size() - 1)] : nullptr;
			if (cut && grow < 2.0f) {
				const Cut::Level& level = cut->Levels.back();
				const float wide = part.Get(P::Width) / scan->Wide * piece.Length * grow;
				const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
				for (const glm::vec4& p : level.Points) {
					const float y = glm::clamp(p.y, 0.0f, 1.0f);
					const Station st = piece.At(piece.T0 + (piece.T1 - piece.T0) * y);
					AddVertex(s, at(st.Position) + st.Side * (p.x * wide), normal, { p.z, p.w }, { c.Random, y }, { piece.SwayAt(y), c.Color.g, c.Flutter * y * y, c.Color.a });
				}
				for (size_t i = 0; i + 2 < level.Indices.size(); i += 3) Triangle(to, first + level.Indices[i], first + level.Indices[i + 2], first + level.Indices[i + 1]);
				return;
			}
			const bool sprig = scan && scan->Mask || part.As<Pattern>(P::Pattern) == Pattern::Needles;   // (its shape is cut out of the whole of it)
			const float length = glm::distance(base, middle.Position) + glm::distance(middle.Position, tip);
			const float half = cut && sprig ? 0.5f * part.Get(P::Width) * piece.Length * grow : c.Area * grow * grow / std::max(length, 1e-6f) * (sprig ? 0.5f : 1.0f);
			const float left = cut ? cut->Left * (sprig ? 1.0f : 0.5f) : 0.0f, right = cut ? cut->Right * (sprig ? 1.0f : 0.5f) : 1.0f;
			const auto image = [&](float x, float y) { const float across = glm::mix(left, right, x); return cut ? glm::vec2(cut->Map.x + cut->Map.y * across, cut->Map.z + cut->Map.w * glm::clamp(y, 0.06f, 0.94f)) : glm::vec2(x, y); };
			const auto add = [&](const glm::vec3& p, float x, float y) { return AddVertex(s, p, normal, image(x, y), { c.Random, y }, { piece.SwayAt(y), c.Color.g, c.Flutter * y * y, c.Color.a }); };
			if (sprig) {
				uint32_t row[3][2];
				const Station* line[3] = { &piece.Line.front(), &middle, &piece.Line.back() };
				for (int i = 0; i < 3; i++) for (int k = 0; k < 2; k++) row[i][k] = add(at(line[i]->Position) + line[i]->Side * (k ? half : -half), static_cast<float>(k), i * 0.5f);
				for (int i = 0; i < 2; i++) { Triangle(to, row[i][0], row[i][1], row[i + 1][1]); Triangle(to, row[i][0], row[i + 1][1], row[i + 1][0]); }
				return;
			}
			const uint32_t a = add(base, 0.5f, 0.0f), l = add(middle.Position - middle.Side * half, 0.0f, 0.5f), r = add(middle.Position + middle.Side * half, 1.0f, 0.5f), b = add(tip, 0.5f, 1.0f);
			Triangle(to, a, r, l); Triangle(to, l, r, b);
		}

		// Two pyramids
		void Body(Surface& s, const Part& part, const Piece& piece, const Common& c, float grow) {
			const glm::vec3 base = piece.Line.front().Position, tip = piece.Line.back().Position, middle = (base + tip) * 0.5f, along = Unit(tip - base), side = Across(along), other = glm::cross(along, side);
			const float half = part.Get(P::Width) * 0.5f * piece.Scale * grow, tall = glm::distance(base, tip) * 0.5f * grow;
			const auto add = [&](const glm::vec3& way, float reach, float y) { return AddVertex(s, middle + way * reach, way, { 0.5f, y }, { c.Random, y }, { c.Color.r, c.Color.g, c.Flutter, c.Color.a }); };
			const uint32_t low = add(-along, tall, 0.0f), high = add(along, tall, 1.0f);
			uint32_t ring[4];
			for (int i = 0; i < 4; i++) ring[i] = add(side * std::cos(i * kPi * 0.5f) + other * std::sin(i * kPi * 0.5f), half, 0.5f);
			for (int i = 0; i < 4; i++) { Triangle(s.Far.Indices, ring[i], high, ring[(i + 1) % 4]); Triangle(s.Far.Indices, ring[(i + 1) % 4], low, ring[i]); }
		}

		// A tube of three sides. `grow`: how much thicker
		void Stem(Surface& s, const Part& part, const Piece& piece, const Common& c, float grow) {
			const std::shared_ptr<const Scan> scan = FindScan(part.Scan);
			const float picture = scan ? 1.0f / (scan->Meters.y * part.Get(P::PatternSize)) : 1.0f, turn = scan ? 0.2f : 1.0f;
			uint32_t last[3]{};
			const Station line[3] = { piece.Line.front(), piece.At((piece.T0 + piece.T1) * 0.5f), piece.Line.back() };
			for (int i = 0; i < 3; i++) {
				const glm::vec3 other = glm::cross(line[i].Along, line[i].Side);
				uint32_t ring[3];
				for (int k = 0; k < 3; k++) {
					const glm::vec3 away = line[i].Side * std::cos(k * kTau / 3.0f) + other * std::sin(k * kTau / 3.0f);
					ring[k] = AddVertex(s, line[i].Position + away * (line[i].Radius * grow * 1.2f), away, { k / 3.0f * turn, line[i].Distance * picture }, { c.Random, line[i].Radius }, { piece.SwayAt(line[i].T), c.Color.g, -i * 0.5f, c.Color.a });
				}
				if (i > 0) for (int k = 0; k < 3; k++) {
					const int n = (k + 1) % 3;
					Triangle(s.Far.Indices, last[k], last[n], ring[n]); Triangle(s.Far.Indices, last[k], ring[n], ring[k]);
				}
				std::copy(ring, ring + 3, last);
			}
		}
	}

	void MakeFar(const Part& part, Surface& s, size_t index, const std::vector<Piece>& pieces) {
		s.Near = s.Vertices.size();
		if (part.Is != Kind::Leaf && part.Is != Kind::Body && !(part.Is == Kind::Stem && part.On)) return;
		if (part.Is == Kind::Stem && (part.Get(P::Bare) > 0.0f || IsOpen(part))) return;   // (its bark is not all of its skin)
		std::vector<const Piece*> mine;
		double size = 0.0;
		for (const Piece& one : pieces) {
			if (one.Surface != index || one.IndexCount == 0 || one.Line.size() < 2) continue;
			mine.push_back(&one);
			size += part.Is == Kind::Stem ? one.Line.front().Radius + one.Line.back().Radius : part.Is == Kind::Body ? part.Get(P::Width) * one.Scale : one.Length;
		}
		if (mine.size() < kMany) return;
		size /= static_cast<double>(mine.size());

		// The error is what a view compares with a pixel: a leaf has some ten when it changes, a twig one or two
		constexpr Level leaves[kMaxMeshLods] = { { 1.0f, 0.07f }, { 0.5f, 0.15f }, { 0.125f, 0.4f }, { 0.03f, 1.0f } };
		constexpr Level stems[kMaxMeshLods] = { { 1.0f, 0.35f }, { 0.5f, 0.9f }, { 0.25f, 1.8f }, { 0.0625f, 4.0f } };
		for (const Level& level : part.Is == Kind::Stem ? stems : leaves) {
			if (mine.size() * level.Kept < kFew) break;
			const uint32_t first = static_cast<uint32_t>(s.Far.Indices.size());
			for (const Piece* piece : mine) {
				if (Chance(piece->Key, 8001) >= level.Kept) continue;
				const Common common = CommonOf(s, *piece);
				if (part.Is == Kind::Leaf) Leaf(s, part, *piece, common, 1.0f / std::sqrt(level.Kept));
				else if (part.Is == Kind::Body) Body(s, part, *piece, common, 1.0f / std::sqrt(level.Kept));
				else Stem(s, part, *piece, common, 1.0f / level.Kept);
			}
			s.Far.Levels.push_back({ first, static_cast<uint32_t>(s.Far.Indices.size()) - first, static_cast<float>(size) * level.Error });
		}
	}

}
