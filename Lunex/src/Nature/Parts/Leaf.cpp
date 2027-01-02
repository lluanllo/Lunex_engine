#include "stpch.h"
#include "Pieces.h"
#include "Nature/Scan.h"

#include <algorithm>
#include <cmath>

// Leaves, blades of grass, needles, petals, membranes: a sheet with an outline, folded, bent and waved

namespace Lunex::Nature {

	namespace {
		// Half of the width at a height, 1 at its widest
		float HalfWidth(const Part& part, float u) {
			const float lobes = part.Get(P::Lobes), depth = part.Get(P::LobeDepth);
			const auto arch = [](float t) { return std::max(0.0f, std::sin(kPi * glm::clamp(t, 0.0f, 1.0f))); };
			u = glm::clamp(u, 0.0f, 1.0f);
			switch (part.As<Outline>(P::Outline)) {
				case Outline::Strip: return (0.55f + 0.45f * Smooth(0.0f, 0.3f, u)) * std::sqrt(std::max(0.0f, 1.0f - u * u * u));
				case Outline::Oval: return std::pow(arch(u), 0.75f);
				case Outline::Elliptic: return std::pow(arch(u), 0.55f);
				case Outline::Lance: return arch(std::pow(u, 0.62f)) * (1.0f - 0.35f * u) * 1.18f;
				case Outline::Drop: return std::pow(arch(std::pow(u, 0.5f)), 0.9f);
				case Outline::Heart: return std::sqrt(std::min(1.0f, u * 9.0f)) * std::pow(1.0f - u, 0.72f) * (1.0f + 0.25f * u) * 1.05f;
				case Outline::Disc: return std::sqrt(std::max(0.0f, 1.0f - (2 * u - 1) * (2 * u - 1)));
				case Outline::Fan: return std::pow(u, 0.9f) * (u > 0.93f ? 1.0f - (u - 0.93f) * 5.0f : 1.0f);
				case Outline::Needle: return 1.0f - std::pow(u, 5.0f) * 0.9f;
				case Outline::Lobed: {
					const float whole = std::pow(arch(std::pow(u, 0.8f)), 0.6f);
					return whole * (1.0f - depth * 0.75f * std::pow(0.5f + 0.5f * std::cos(kTau * lobes * u), 1.4f));
				}
				case Outline::Petal: return std::pow(arch(std::pow(u, 1.7f) * 0.95f + 0.02f), 0.7f);
				case Outline::Spoon: return 0.22f + 0.78f * std::sqrt(std::max(0.0f, 1.0f - std::pow((u - 0.68f) / 0.32f, 2.0f))) * Smooth(0.36f, 0.5f, u);
				default: return 1.0f;
			}
		}

		struct Sheet {
			const Part& Of;
			const Site& At;
			float Length, Half, Thick;
			glm::vec3 X, Y, Z;                 // across, along, its face
			std::vector<glm::vec3> Middle, Ahead, Up;   // the middle line
			float Phase;

			// The middle line, bent; `rows` steps
			void Bow(int rows) {
				const float curl = glm::radians(Of.Get(P::Curl)) * (0.75f + 0.5f * Chance(At.Key, 3001)), weight = Of.Get(P::Weight);
				glm::vec3 p = At.Position, d = Y, n = Z;
				for (int i = 0; i <= rows; i++) {
					Middle.push_back(p); Ahead.push_back(d); Up.push_back(n);
					const float u = (i + 0.5f) / rows, turn = curl * (0.35f + 1.3f * u) / rows;
					d = Turned(d, X, -turn); n = Turned(n, X, -turn);
					const glm::vec3 level = glm::cross(d, glm::vec3(0, 1, 0));
					if (const float flat = glm::length(level); weight > 0.0f && flat > 1e-4f) {
						const float fall = -weight * flat * (0.5f + 1.5f * u) * 2.0f / rows;
						d = Unit(Turned(d, level / flat, fall)); n = Turned(n, level / flat, fall);
					}
					p += d * (Length / rows);
				}
			}
			glm::vec3 Point(int row, int rows, float across, float half) const { return Point(Middle[row], Ahead[row], Up[row], static_cast<float>(row) / rows, across, half); }
			// Anywhere along it
			glm::vec3 Point(float u, float across, float half) const {
				const float at = glm::clamp(u, 0.0f, 1.0f) * (Middle.size() - 1);
				const size_t i = std::min(static_cast<size_t>(at), Middle.size() - 2);
				const float f = at - i;
				return Point(glm::mix(Middle[i], Middle[i + 1], f), Unit(glm::mix(Ahead[i], Ahead[i + 1], f)), Unit(glm::mix(Up[i], Up[i + 1], f)), u, across, half);
			}
			glm::vec3 Point(const glm::vec3& middle, const glm::vec3& ahead, const glm::vec3& up, float u, float across, float half) const {
				const float a = std::abs(across);
				const float fold = glm::radians(Of.Get(P::Fold)), out = across * half * std::cos(fold);
				float rise = a * half * std::sin(fold) + Of.Get(P::Cup) * across * across * half * 0.9f;
				if (const float ruffle = Of.Get(P::Ruffle); ruffle > 0.0f) rise += ruffle * a * a * Half * 0.55f * std::sin(u * Of.Get(P::Ruffles) * kTau + Phase + (across > 0 ? 1.3f : 0.0f));
				return middle + glm::normalize(glm::cross(ahead, up)) * out + up * rise;
			}
		};

		void Triangle(Surface& s, uint32_t a, uint32_t b, uint32_t c) { s.Indices.insert(s.Indices.end(), { a, b, c }); }

		// The normals of what was added, from its triangles
		void Normals(Surface& s, uint32_t firstVertex, size_t firstIndex) {
			for (uint32_t i = firstVertex; i < s.Vertices.size(); i++) s.Vertices[i].Normal = glm::vec3(0.0f);
			for (size_t i = firstIndex; i + 2 < s.Indices.size(); i += 3) {
				Vertex &a = s.Vertices[s.Indices[i]], &b = s.Vertices[s.Indices[i + 1]], &c = s.Vertices[s.Indices[i + 2]];
				const glm::vec3 n = glm::cross(b.Position - a.Position, c.Position - a.Position);
				a.Normal += n; b.Normal += n; c.Normal += n;
			}
			for (uint32_t i = firstVertex; i < s.Vertices.size(); i++) s.Vertices[i].Normal = Unit(s.Vertices[i].Normal);
		}

		// One of the leaves of a photograph, laid on the sheet
		void Photographed(Surface& s, const Sheet& leaf, const Cut& cut, float wide, float detail, const Piece& piece, const glm::vec2& uv1, const glm::vec4& color) {
			const Cut::Level& level = cut.Levels[std::min<size_t>(detail >= 0.9f ? 0 : detail >= 0.3f ? 1 : 2, cut.Levels.size() - 1)];
			const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
			for (const glm::vec4& p : level.Points) {
				const float x = p.x * wide * leaf.Length / std::max(leaf.Half, 1e-6f), u = glm::clamp(p.y, 0.0f, 1.0f);
				AddVertex(s, leaf.Point(u, x, leaf.Half), leaf.Z, { p.z, p.w }, { uv1.x, u }, { piece.SwayAt(u), color.g, color.b * u * u, color.a });
			}
			for (size_t i = 0; i + 2 < level.Indices.size(); i += 3) Triangle(s, first + level.Indices[i], first + level.Indices[i + 2], first + level.Indices[i + 1]);   // (its pictures count down)
		}

		// Fingers from one point: maple, palm, a star
		void Hand(Surface& s, const Sheet& leaf, float detail, const glm::vec2& uv1, const glm::vec4& color) {
			const Part& part = leaf.Of;
			const int fingers = std::max(1, part.Int(P::Lobes)), steps = std::max(2, static_cast<int>(std::round(4 * std::sqrt(detail)))) * fingers;
			const float open = glm::radians(150.0f), depth = part.Get(P::LobeDepth), stalk = part.Get(P::Stalk) * leaf.Length, reach = leaf.Length - stalk;
			const glm::vec3 center = leaf.Middle[0] + leaf.Y * stalk;
			const auto point = [&](float angle, float outAway) {
				const float x = std::sin(angle) * outAway, y = std::cos(angle) * outAway, share = outAway / std::max(reach, 1e-6f);
				float rise = part.Get(P::Cup) * outAway * share * 0.6f + std::abs(std::sin(fingers * angle * 0.5f)) * std::sin(glm::radians(part.Get(P::Fold))) * outAway * 0.35f;
				rise -= share * share * reach * (glm::radians(part.Get(P::Curl)) * 0.4f);
				rise += part.Get(P::Ruffle) * share * reach * 0.12f * std::sin(angle * part.Get(P::Ruffles) * 2.0f + leaf.Phase);
				const glm::vec3 p = center + leaf.X * (x * leaf.Half * 2.0f / std::max(reach, 1e-6f)) + leaf.Y * y + leaf.Z * rise;
				return p - glm::vec3(0, part.Get(P::Weight) * share * share * reach * 0.5f, 0);
			};
			const uint32_t middle = AddVertex(s, center, leaf.Z, { 0.5f, 0.0f }, { uv1.x, 0.0f }, glm::vec4(glm::vec3(color.r, color.g, 0.0f), color.a));
			uint32_t last = 0;
			for (int i = 0; i <= steps; i++) {
				const float angle = -open + 2.0f * open * i / steps, wave = std::abs(std::cos(kPi * fingers * (i / static_cast<float>(steps) - 0.5f) + (fingers % 2 ? 0.0f : kPi * 0.5f)));
				const float outAway = reach * (1.0f - 0.38f * std::pow(std::abs(angle) / open, 1.5f)) * glm::mix(1.0f - depth * 0.85f, 1.0f, std::pow(wave, 1.8f));
				uint32_t ring[2];
				for (int k = 0; k < 2; k++) {
					const float f = outAway * (k ? 1.0f : 0.5f);
					ring[k] = AddVertex(s, point(angle, f), leaf.Z, { 0.5f + 0.5f * std::sin(angle) * f / reach, std::max(0.0f, std::cos(angle)) * f / reach }, { uv1.x, f / reach }, { color.r, color.g, color.b * f / reach, color.a });
				}
				if (i > 0) { Triangle(s, middle, ring[0], last); Triangle(s, last, ring[0], last + 1); Triangle(s, last + 1, ring[0], ring[1]); }
				last = ring[0];
			}
			if (stalk > 0.0f) {
				const float half = leaf.Half * 0.035f + 0.0003f;
				const uint32_t a = AddVertex(s, leaf.Middle[0] - leaf.X * half, leaf.Z, { 0.5f, 0 }, { uv1.x, 0 }, { color.r, color.g, 0, color.a }), b = AddVertex(s, leaf.Middle[0] + leaf.X * half, leaf.Z, { 0.5f, 0 }, { uv1.x, 0 }, { color.r, color.g, 0, color.a });
				Triangle(s, a, b, middle);
			}
		}
	}

	void MakeLeaf(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		Sheet leaf{ part, site };
		const Outline outline = part.As<Outline>(P::Outline);
		leaf.Length = part.Get(P::Length) * site.Scale;
		if (leaf.Length < 1e-4f) return;
		leaf.Half = leaf.Length * part.Get(P::Width) * 0.5f;
		leaf.Thick = part.Get(P::Thick) * leaf.Half;
		leaf.Phase = Chance(site.Key, 3003) * kTau;
		leaf.Y = site.Direction;
		// Its face: where the thing it grows on says, or the light
		glm::vec3 face = Unit(site.Face - leaf.Y * glm::dot(site.Face, leaf.Y), Across(leaf.Y));
		if (const float light = part.Get(P::FaceLight); light > 0.0f) {
			const glm::vec3 sky = glm::vec3(0, 1, 0) - leaf.Y * leaf.Y.y;
			if (glm::length(sky) > 0.05f) face = Unit(face * (1.0f - light) + glm::normalize(sky) * light, face);
			face = Unit(face - leaf.Y * glm::dot(face, leaf.Y), Across(leaf.Y));
		}
		leaf.Z = Turned(face, leaf.Y, Either(site.Key, 3005) * glm::radians(part.Get(P::AngleVary)) * 0.6f);
		leaf.X = glm::cross(leaf.Y, leaf.Z);

		const float detail = part.Get(P::Detail) * w.Of.Detail;
		const bool bent = std::abs(part.Get(P::Curl)) > 8.0f || part.Get(P::Weight) > 0.05f, waved = part.Get(P::Ruffle) > 0.02f;
		int rows = outline == Outline::Needle ? (bent ? 3 : 1) : outline == Outline::Strip ? 5 : outline == Outline::Lobed ? 4 * part.Int(P::Lobes) + 2 : 6;
		if (bent) rows += static_cast<int>(std::abs(part.Get(P::Curl)) / 40.0f);
		if (waved) rows = std::max(rows, part.Int(P::Ruffles) * 5);
		if (outline != Outline::Needle) rows = std::max(detail < 0.25f ? 2 : 3, static_cast<int>(std::round(rows * std::sqrt(detail))));
		rows = std::min(rows, 96);
		// (an elliptic one with little detail is a hexagon: four triangles, none of them wasted)
		const bool hexagon = outline == Outline::Elliptic && detail < 0.25f && leaf.Thick <= 0.0f, diamond = hexagon && detail < 0.1f;   // (or two)
		if (hexagon) rows = diamond ? 2 : 3;
		// (a slight fold of a leaf with little detail is not worth twice its triangles)
		const bool across = std::abs(part.Get(P::Fold)) * std::min(detail, 1.0f) > 4.0f || part.Get(P::Cup) != 0.0f || waved || leaf.Thick > 0.0f;
		const int half = outline == Outline::Needle && leaf.Thick <= 0.0f ? 0 : !across ? 0 : std::abs(part.Get(P::Cup)) > 0.15f || waved || leaf.Thick > 0.0f ? std::max(1, static_cast<int>(std::round(2 * std::sqrt(detail)))) : 1;

		const size_t index = w.SurfaceOf(part, Skin::Outside);
		Surface& s = w.Out.Surfaces[index];
		Piece piece;
		piece.Of = &part;
		piece.Key = site.Key;
		piece.Length = leaf.Length;
		piece.Sway = site.Sway;
		piece.Moment = site.Moment;
		piece.Scale = site.Scale;
		piece.Surface = index;
		piece.FirstIndex = s.Indices.size();
		const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
		const glm::vec2 uv1(Chance(site.Key, 3007), 0.0f);
		// (a leaf that comes out of the ground is a blade: all of it leans)
		if (part.On == 0) piece.Bend = 0.3f * leaf.Length * std::pow(1.0f - 0.8f * part.Get(P::Thick), 2.0f);
		const glm::vec4 color(site.Sway, site.Moment, 0.22f * leaf.Length * (1.0f - part.Get(P::Thick) * 0.8f), 1.0f);

		const std::shared_ptr<const Scan> scan = FindScan(part.Scan);
		const Cut* cut = scan && !scan->Cuts.empty() ? &scan->Cuts[std::min(static_cast<size_t>(Chance(site.Key, 3011) * scan->Cuts.size()), scan->Cuts.size() - 1)] : nullptr;
		if (cut) rows = std::clamp(rows, bent ? 6 : 3, 24);
		leaf.Bow(rows);
		if (cut) Photographed(s, leaf, *cut, part.Get(P::Width) / scan->Wide, detail, piece, uv1, color);
		else if (outline == Outline::Hand) Hand(s, leaf, detail, uv1, color);
		else if (hexagon) {
			// (in a crown kept in a shape it is pointed, wider below its middle: two equal shoulders read as a square)
			const bool pointed = !diamond && static_cast<bool>(w.Envelope);
			const auto add = [&](int row, float x) {
				const float u = pointed && row > 0 && row < rows ? (row == 1 ? 0.28f : 0.64f) : static_cast<float>(row) / rows;
				const float wide = x == 0.0f ? 0.0f : leaf.Half * (pointed ? (row == 1 ? 0.92f : 0.68f) : HalfWidth(part, u));
				return AddVertex(s, pointed ? leaf.Point(u, x, wide) : leaf.Point(row, rows, x, wide), leaf.Z, { 0.5f + 0.5f * x * (wide / std::max(leaf.Half, 1e-6f)), u }, { uv1.x, u }, { piece.SwayAt(u), color.g, color.b * u * u, color.a });
			};
			const uint32_t base = add(0, 0.0f), a = add(1, -1.0f), b = add(1, 1.0f);
			if (diamond) { const uint32_t tip = add(2, 0.0f); Triangle(s, base, b, a); Triangle(s, a, b, tip); }
			else {
				const uint32_t c = add(2, -1.0f), d = add(2, 1.0f), tip = add(3, 0.0f);
				Triangle(s, base, b, a); Triangle(s, a, b, d); Triangle(s, a, d, c); Triangle(s, c, d, tip);
			}
		}
		else {
			const float stalk = part.Get(P::Stalk);
			const int columns = half == 0 ? 2 : half * 2 + 1, sheets = leaf.Thick > 0.0f ? 2 : 1;
			for (int side = 0; side < sheets; side++) {
				const uint32_t start = static_cast<uint32_t>(s.Vertices.size());
				for (int i = 0; i <= rows; i++) {
					const float u = static_cast<float>(i) / rows, blade = (u - stalk) / (1.0f - stalk);
					const float wide = leaf.Half * std::max(blade > 0.0f ? HalfWidth(part, blade) : 0.0f, i == rows ? 0.0f : 0.045f);
					for (int c = 0; c < columns; c++) {
						const float x = -1.0f + 2.0f * c / (columns - 1);
						glm::vec3 p = leaf.Point(i, rows, x, wide);
						// (a fleshy leaf is thick in its middle and thin at its edges and its tip)
						if (sheets == 2) p += leaf.Up[i] * ((side ? -1.0f : 0.35f) * leaf.Thick * std::sqrt(std::max(0.0f, 1.0f - x * x)) * std::min(1.0f, wide / leaf.Half * 1.6f));
						AddVertex(s, p, leaf.Z, { 0.5f + 0.5f * x * (wide / std::max(leaf.Half, 1e-6f)), u }, { uv1.x, u }, { piece.SwayAt(u), color.g, color.b * u * u, color.a });
					}
				}
				for (int i = 0; i < rows; i++) for (int c = 0; c + 1 < columns; c++) {
					const uint32_t p = start + i * columns + c, q = p + columns;
					if (side == 0) { Triangle(s, p, p + 1, q + 1); Triangle(s, p, q + 1, q); }
					else { Triangle(s, p, q + 1, p + 1); Triangle(s, p, q, q + 1); }
				}
			}
		}
		Normals(s, first, piece.FirstIndex);
		// What covers a trunk or a stone gets the light that they get, on both sides: each one is a sheet of its own then
		if (const Part* host = part.On ? w.Of.Find(part.On) : nullptr; host && (part.As<Place>(P::Place) == Place::Surface || host->Is == Kind::Rock || host->Is == Kind::Model) && glm::dot(leaf.Y, site.Normal) > 0.35f) {
			const size_t vertices = s.Vertices.size() - first, indices = s.Indices.size() - piece.FirstIndex;
			const float apart = leaf.Length * 0.004f;
			for (size_t i = 0; i < vertices; i++) {
				Vertex back = s.Vertices[first + i];
				const glm::vec3 n = back.Normal;
				s.Vertices[first + i].Normal = Unit(site.Normal + n * 0.4f, n);
				s.Vertices[first + i].Position += n * apart;
				back.Normal = Unit(site.Normal - n * 0.4f, n);
				back.Position -= n * apart;
				s.Vertices.push_back(back);
			}
			for (size_t i = 0; i < indices; i += 3) {
				const uint32_t a = s.Indices[piece.FirstIndex + i], b = s.Indices[piece.FirstIndex + i + 1], c = s.Indices[piece.FirstIndex + i + 2], over = static_cast<uint32_t>(vertices);
				Triangle(s, a + over, c + over, b + over);
			}
		}
		piece.IndexCount = s.Indices.size() - piece.FirstIndex;
		for (int i = 0; i <= rows; i++) {
			const float u = static_cast<float>(i) / rows;
			piece.Line.push_back({ leaf.Middle[i], leaf.Ahead[i], leaf.X, leaf.Half * 0.1f, u * leaf.Length, u });
		}
		pieces.push_back(std::move(piece));
	}

}
