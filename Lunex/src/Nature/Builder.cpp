#include "stpch.h"
#include "Builder.h"
#include "Parts/Pieces.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Nature {

	Station Piece::At(float t) const {
		const float along = glm::clamp((t - T0) / std::max(T1 - T0, 1e-6f), 0.0f, 1.0f) * Line.back().Distance;
		size_t i = 1;
		while (i + 1 < Line.size() && Line[i].Distance < along) i++;
		const Station &a = Line[i - 1], &b = Line[i];
		const float f = glm::clamp((along - a.Distance) / std::max(b.Distance - a.Distance, 1e-6f), 0.0f, 1.0f);
		Station s;
		s.Position = glm::mix(a.Position, b.Position, f);
		s.Along = Unit(glm::mix(a.Along, b.Along, f));
		s.Side = Unit(glm::mix(a.Side, b.Side, f), a.Side);
		s.Radius = glm::mix(a.Radius, b.Radius, f);
		s.Distance = along;
		s.T = t;
		return s;
	}

	size_t Workshop::SurfaceOf(const Part& part, Skin skin) {
		for (size_t i = Out.Surfaces.size(); i-- > 0;) if (Out.Surfaces[i].Part == part.Id && Out.Surfaces[i].Of == skin) return i;
		Out.Surfaces.push_back({ part.Id, skin });
		return Out.Surfaces.size() - 1;
	}

	uint32_t AddVertex(Surface& s, const glm::vec3& p, const glm::vec3& n, const glm::vec2& uv, const glm::vec2& uv1, const glm::vec4& color) {
		Vertex v{};
		v.Position = p; v.Normal = n; v.TexCoords = uv; v.TexCoords1 = uv1; v.Color = color;
		s.Vertices.push_back(v);
		return static_cast<uint32_t>(s.Vertices.size()) - 1;
	}

	namespace {
		enum Question : uint32_t { Where = 1000, Around, Open, Size, Face, Height, Spin };

		float SizeOf(const Part& part, uint64_t key, float along) {
			return part.Sizes.At(along) * std::max(0.05f, 1.0f + Either(key, Size) * part.Get(P::SizeVary));
		}

		void OnGround(const Part& part, uint64_t seed, std::vector<Site>& sites) {
			const int amount = part.Int(P::Amount);
			const float area = part.Get(P::Area);
			for (int i = 0; i < amount; i++) {
				const uint64_t key = Mix(seed, i);
				// From the middle out, each one far from the last
				const float out = amount == 1 ? 0.0f : std::sqrt((i + 0.5f) / amount), turn = glm::radians(part.Get(P::Turn)) * i + (part.As<Arrange>(P::Arrange) == Arrange::Random ? Chance(key, Around) * kTau : 0.0f);
				const float r = area * glm::clamp(out + Either(key, Where) * 0.35f / std::sqrt(static_cast<float>(amount)), 0.0f, 1.0f);
				const glm::vec3 away(std::cos(turn), 0.0f, std::sin(turn));
				const float open = glm::radians(glm::mix(part.Get(P::Angle), part.Get(P::AngleEnd), out) + Either(key, Open) * part.Get(P::AngleVary));
				Site s;
				s.Key = key;
				s.Position = area > 0.0f ? away * r : glm::vec3(0.0f);
				s.Direction = Unit(glm::vec3(0, std::cos(open), 0) + away * std::sin(open));
				s.Face = Unit(glm::vec3(0, std::sin(open), 0) - away * std::cos(open));
				s.Scale = SizeOf(part, key, out);
				s.Moment = Chance(key, Spin);
				sites.push_back(s);
			}
		}

		void OnStem(const Part& part, const Piece& host, uint64_t seed, float longest, std::vector<Site>& sites) {
			const bool tip = part.As<Place>(P::Place) == Place::Tip;
			if (tip && host.T1 < 0.999f) return;
			const int group = std::max(1, part.Int(P::Group));
			// (a short branch has fewer: they are as far from each other as in a long one)
			const float share = longest > 0.0f ? host.Length / longest : 1.0f;
			const int amount = tip ? part.Int(P::Amount) : std::max(1, static_cast<int>(std::ceil(part.Int(P::Amount) * std::min(1.0f, share * 1.05f) - 0.05f)));
			const float from = std::min(part.Get(P::From), part.Get(P::To)), to = std::max(part.Get(P::From), part.Get(P::To));
			const float first = Chance(host.Key, part.Id * 7u + 3u) * kTau;
			const Arrange order = part.As<Arrange>(P::Arrange);
			for (int i = 0; i < amount; i++) {
				const int step = i / group, within = i % group, steps = (amount + group - 1) / group;
				const uint64_t key = Mix(seed, i);
				float along = steps == 1 ? 0.5f : (step + 0.5f + Either(Mix(seed, step), Where) * (order == Arrange::Random ? 0.5f : 0.28f)) / steps;
				if (order == Arrange::Random) along = (i + Chance(key, Where)) / amount;
				const float t = tip ? 1.0f : glm::mix(from, to, along);
				if (!tip && (t < host.T0 || t > host.T1)) continue;
				const Station at = host.At(t);
				float around = first;
				if (order == Arrange::TwoRows) around = (group > 1 ? within * kTau / group : (i & 1) * kPi) + Either(key, Around) * 0.12f;
				else if (order == Arrange::Random) around += Chance(key, Around) * kTau;
				else around += glm::radians(part.Get(P::Turn)) * step + within * kTau / group + Either(key, Around) * 0.15f;
				const glm::vec3 other = glm::cross(at.Along, at.Side);
				glm::vec3 away = at.Side * std::cos(around) + other * std::sin(around);
				// Two rows: to the sides of a level stem, not up and down
				if (order == Arrange::TwoRows) {
					const glm::vec3 level = Unit(glm::cross(at.Along, glm::vec3(0, 1, 0)), at.Side), over = glm::cross(level, at.Along);
					away = level * std::cos(around) + over * std::sin(around);
				}
				const float spread = tip && amount > 1 ? std::sqrt((step + 0.5f) / steps) : along;
				const float open = glm::radians(glm::mix(part.Get(P::Angle), part.Get(P::AngleEnd), spread) + Either(key, Open) * part.Get(P::AngleVary));
				Site s;
				s.Key = key;
				s.Direction = Unit(at.Along * std::cos(open) + away * std::sin(open));
				s.Face = Unit(at.Along * std::sin(open) - away * std::cos(open));
				s.Normal = tip ? at.Along : away;
				if (part.Is == Kind::Plate) { s.Direction = at.Along; s.Face = away; }   // (it lies on it, along the stem)
				// Stems are born inside, the rest on the skin. A fallen trunk under the ground has nothing
				const float skin = tip ? (part.Get(P::Area) > 0.0f ? part.Get(P::Area) * std::sqrt((i + 0.5f) / amount) : at.Radius * 0.6f * (amount > 1 ? 1.0f : 0.0f)) : at.Radius * (part.Is == Kind::Stem ? 0.35f : 0.97f);
				s.Position = at.Position + away * skin;
				s.HostRadius = at.Radius;
				s.HostLength = host.Length;
				s.Scale = SizeOf(part, key, spread) * host.Scale;
				s.Sway = host.SwayAt(t);
				s.Moment = host.Of->On == 0 ? Chance(key, Spin) : host.Moment + Either(key, Spin) * 0.06f;
				sites.push_back(s);
			}
		}

		void OnSurface(Workshop& w, const Part& part, const Piece& host, uint64_t seed, std::vector<Site>& sites) {
			const Surface& surface = w.Out.Surfaces[host.Surface];
			const bool plant = host.Of->Is != Kind::Rock && host.Of->Is != Kind::Model;
			const bool vein = !plant && host.Of->Get(P::Veins) > 0.0f && part.Is == Kind::Crystal;   // (crystals come out of the veins)
			float low = FLT_MAX, high = -FLT_MAX;
			for (size_t i = host.FirstIndex; i < host.FirstIndex + host.IndexCount; i++) {
				const float y = surface.Vertices[surface.Indices[i]].Position.y;
				low = std::min(low, y); high = std::max(high, y);
			}
			const float from = std::min(part.Get(P::From), part.Get(P::To)), to = std::max(part.Get(P::From), part.Get(P::To)), up = part.Get(P::FacingUp);
			std::vector<std::pair<float, size_t>> ground;   // area up to here, first index
			float area = 0.0f;
			for (size_t i = host.FirstIndex; i + 2 < host.FirstIndex + host.IndexCount; i += 3) {
				const Vertex &a = surface.Vertices[surface.Indices[i]], &b = surface.Vertices[surface.Indices[i + 1]], &c = surface.Vertices[surface.Indices[i + 2]];
				const glm::vec3 n = glm::cross(b.Position - a.Position, c.Position - a.Position), middle = (a.Position + b.Position + c.Position) / 3.0f;
				const float size = glm::length(n), h = (middle.y - low) / std::max(high - low, 1e-6f);
				if (size < 1e-12f || n.y / size < up || h < from || h > to || middle.y < 0.0f && host.Of->On == 0) continue;
				if (vein && std::max({ a.Color.b, b.Color.b, c.Color.b }) < 0.75f) continue;
				area += size;
				ground.push_back({ area, i });
			}
			if (ground.empty()) return;
			const int amount = part.Int(P::Amount);
			for (int k = 0; k < amount; k++) {
				const uint64_t key = Mix(seed, k);
				// Even, not in heaps: each one has its share of the area
				const float at = part.As<Arrange>(P::Arrange) == Arrange::Random ? Chance(key, Where) : glm::fract((k + 0.5f) * 0.618034f + Either(key, Where) * 0.3f / amount);
				const auto found = std::lower_bound(ground.begin(), ground.end(), std::make_pair(at * area, size_t(0)));
				const size_t i = (found == ground.end() ? ground.back() : *found).second;
				const Vertex &a = surface.Vertices[surface.Indices[i]], &b = surface.Vertices[surface.Indices[i + 1]], &c = surface.Vertices[surface.Indices[i + 2]];
				float u = Chance(key, Height), v = Chance(key, Spin);
				if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
				const glm::vec3 p = a.Position + (b.Position - a.Position) * u + (c.Position - a.Position) * v;
				const glm::vec3 n = Unit(glm::mix(a.Normal, b.Normal, u) + (c.Normal - a.Normal) * v, Unit(glm::cross(b.Position - a.Position, c.Position - a.Position)));
				const glm::vec3 side = Turned(Across(n), n, Chance(key, Around) * kTau);
				const float open = glm::radians(part.Get(P::Angle) * Chance(key, Face) + Either(key, Open) * part.Get(P::AngleVary));
				Site s;
				s.Key = key;
				s.Position = p;
				s.Normal = n;
				s.Direction = Unit(n * std::cos(open) + side * std::sin(open));
				s.Face = Unit(n * std::sin(open) - side * std::cos(open));
				if (part.Is == Kind::Plate) {
					// (the nearest one: a trunk that lies has all of them at one height)
					const Station& line = *std::min_element(host.Line.begin(), host.Line.end(), [&](const Station& l, const Station& r) {
						const glm::vec3 x = l.Position - p, y = r.Position - p;
						return glm::dot(x, x) < glm::dot(y, y);
					});
					s.Direction = Unit(line.Along - n * glm::dot(line.Along, n), side);
					s.Face = n;
					s.HostRadius = std::max(glm::length(p - line.Position - line.Along * glm::dot(p - line.Position, line.Along)), 0.01f);
				}
				s.Scale = SizeOf(part, key, (p.y - low) / std::max(high - low, 1e-6f)) * host.Scale;
				s.Sway = plant ? a.Color.r : 0.0f;
				s.Moment = plant ? a.Color.g : Chance(key, Spin);
				sites.push_back(s);
			}
		}

		// The light that gets into the crown: what is deep in it is dark. The soft normals of the leaves come from its middle as well
		void LightCrown(const Part& part, Surface& surface) {
			glm::vec3 low(FLT_MAX), high(-FLT_MAX);
			for (const Vertex& v : surface.Vertices) { low = glm::min(low, v.Position); high = glm::max(high, v.Position); }
			const glm::vec3 middle = (low + high) * 0.5f, half = glm::max((high - low) * 0.5f, glm::vec3(1e-4f));
			const float round = part.On && part.Is == Kind::Leaf ? part.Get(P::Round) : 0.0f, thick = std::min({ half.x, half.y, half.z });
			const bool crown = part.On && surface.Vertices.size() > 400 && thick > 0.1f;
			for (Vertex& v : surface.Vertices) {
				const glm::vec3 out = (v.Position - glm::vec3(middle.x, middle.y - half.y * 0.35f, middle.z)) / half;
				if (crown) v.Color.a *= glm::mix(0.35f, 1.0f, Smooth(0.15f, 0.95f, glm::length(out)));
				if (round > 0.0f && crown) {
					const glm::vec3 away = Unit(out);
					v.Normal = Unit(v.Normal * (1.0f - round * 0.75f) + away * (glm::dot(away, v.Normal) < 0.0f ? -round : round) * 0.75f, v.Normal);
				}
			}
		}

		// What is born under others does not get to grow. The light comes from above and a little from the sides: each layer
		// of the crown leaves the ones under it with less
		void FightForLight(const Part& part, uint64_t seed, std::vector<Site>& sites) {
			const float shade = part.Get(P::Shade);
			if (shade <= 0.0f || sites.size() < 40) return;
			constexpr int kSide = 22;
			glm::vec3 low(FLT_MAX), high(-FLT_MAX);
			for (const Site& s : sites) { low = glm::min(low, s.Position); high = glm::max(high, s.Position); }
			const glm::vec3 size = glm::max(high - low, glm::vec3(1e-3f)) * 1.001f;
			const auto cell = [&](const glm::vec3& p) { return glm::clamp(glm::ivec3((p - low) / size * static_cast<float>(kSide)), glm::ivec3(0), glm::ivec3(kSide - 1)); };
			std::vector<float> many(kSide * kSide * kSide, 0.0f), over(kSide * kSide * kSide, 0.0f);
			const auto at = [](int x, int y, int z) { return (y * kSide + z) * kSide + x; };
			for (const Site& s : sites) { const glm::ivec3 c = cell(s.Position); many[at(c.x, c.y, c.z)] += s.Scale * s.Scale; }
			double sum = 0.0;
			for (int y = kSide - 2; y >= 0; y--) for (int z = 0; z < kSide; z++) for (int x = 0; x < kSide; x++) {
				float covered = 0.0f, weight = 0.0f;
				for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
					const float share = i == 0 && j == 0 ? 2.0f : 1.0f;
					weight += share;
					if (x + i < 0 || z + j < 0 || x + i >= kSide || z + j >= kSide) continue;   // (open sky)
					covered += share * (over[at(x + i, y + 1, z + j)] + many[at(x + i, y + 1, z + j)]);
				}
				over[at(x, y, z)] = covered / weight;
			}
			for (const Site& s : sites) { const glm::ivec3 c = cell(s.Position); sum += over[at(c.x, c.y, c.z)]; }
			const float usual = static_cast<float>(sum / sites.size());
			if (usual <= 0.0f) return;
			std::erase_if(sites, [&](const Site& s) {
				const glm::ivec3 c = cell(s.Position);
				return over[at(c.x, c.y, c.z)] / usual > glm::mix(3.2f, 0.55f, shade) * (0.75f + 0.5f * Chance(Mix(seed, s.Key), 1100));
			});
		}

		void Tangents(Surface& s) {
			std::vector<glm::vec3> along(s.Vertices.size(), glm::vec3(0.0f));
			for (const std::vector<uint32_t>* list : { &s.Indices, &s.Far.Indices }) for (size_t i = 0; i + 2 < list->size(); i += 3) {
				const uint32_t* of = list->data() + i;
				const Vertex &a = s.Vertices[of[0]], &b = s.Vertices[of[1]], &c = s.Vertices[of[2]];
				const glm::vec3 e1 = b.Position - a.Position, e2 = c.Position - a.Position;
				const glm::vec2 d1 = b.TexCoords - a.TexCoords, d2 = c.TexCoords - a.TexCoords;
				const float det = d1.x * d2.y - d2.x * d1.y;
				if (std::abs(det) < 1e-14f) continue;
				const glm::vec3 t = (e1 * d2.y - e2 * d1.y) / det;
				for (int k = 0; k < 3; k++) along[of[k]] += t;
			}
			for (size_t i = 0; i < s.Vertices.size(); i++) {
				Vertex& v = s.Vertices[i];
				v.Tangent = Unit(along[i] - v.Normal * glm::dot(v.Normal, along[i]), Across(v.Normal));
				v.Bitangent = glm::cross(v.Normal, v.Tangent);
			}
		}
	}

	Shape Build(const Recipe& recipe, const std::function<bool()>& stop) {
		Shape out;
		Workshop w{ recipe, out, stop };
		std::vector<std::vector<Piece>> pieces(recipe.Parts.size());   // of each part
		std::vector<bool> hidden(recipe.Parts.size(), false);
		for (size_t p = 0; p < recipe.Parts.size() && !w.Enough(); p++) {
			const Part& part = recipe.Parts[p];
			const uint64_t chance = Mix(Mix(recipe.Seed, 0x5EED), part.Id);
			std::vector<Site> sites;
			if (part.On == 0) OnGround(part, chance, sites);
			else {
				const auto host = std::find_if(recipe.Parts.begin(), recipe.Parts.end(), [&](const Part& one) { return one.Id == part.On; }) - recipe.Parts.begin();
				if (host >= static_cast<ptrdiff_t>(p)) continue;
				hidden[p] = hidden[host];
				const bool surface = part.As<Place>(P::Place) == Place::Surface || recipe.Parts[host].Is == Kind::Rock || recipe.Parts[host].Is == Kind::Model;
				float longest = 0.0f;
				for (const Piece& one : pieces[host]) longest = std::max(longest, one.Length);
				for (const Piece& one : pieces[host]) {
					if (surface) OnSurface(w, part, one, Mix(chance, one.Key), sites);
					else OnStem(part, one, Mix(chance, one.Key), longest, sites);
				}
			}
			if (part.On && (part.Is == Kind::Stem || part.Is == Kind::Leaf)) FightForLight(part, chance, sites);
			hidden[p] = hidden[p] || part.Hidden;
			const size_t surfaces = out.Surfaces.size();
			size_t made = 0;
			for (const Site& site : sites) {
				if (site.Scale < 1e-3f) continue;
				if ((made++ & 63) == 0) {
					size_t triangles = 0;
					for (const Surface& s : out.Surfaces) triangles += s.Indices.size() / 3;
					if (triangles > kMaxTriangles) { w.Full = true; out.Warning = "Too many triangles: " + part.Name + " was left half done. Less of it, or less detail"; }
					if (w.Enough()) break;
				}
				switch (part.Is) {
					case Kind::Stem: MakeStem(w, part, site, pieces[p]); break;
					case Kind::Leaf:
						// (crossed: the same one, through itself)
						for (int i = 0, many = std::max(1, part.Int(P::Cross)); i < many; i++) {
							Site turned = site;
							turned.Face = Turned(site.Face, site.Direction, kPi * i / many);
							MakeLeaf(w, part, turned, pieces[p]);
						}
						break;
					case Kind::Model: MakeModel(w, part, site, pieces[p]); break;
					case Kind::Body: MakeBody(w, part, site, pieces[p]); break;
					case Kind::Plate: MakePlate(w, part, site, pieces[p]); break;
					case Kind::Rock: MakeRock(w, part, site, pieces[p]); break;
					case Kind::Crystal: MakeCrystal(w, part, site, pieces[p]); break;
					default: break;
				}
			}
			out.Pieces.push_back({ part.Id, static_cast<uint32_t>(pieces[p].size()) });
			const auto largest = std::max_element(pieces[p].begin(), pieces[p].end(), [](const Piece& a, const Piece& b) { return a.Length < b.Length; });
			if (largest != pieces[p].end() && largest->Line.size() > 1) {
				const Station &base = largest->Line.front(), &tip = largest->Line.back();
				const float length = glm::distance(base.Position, tip.Position);
				const float wide = part.Is == Kind::Leaf || part.Is == Kind::Body || part.Is == Kind::Plate ? part.Get(P::Width) * 0.5f * (part.Is == Kind::Leaf ? largest->Length : largest->Scale) : part.Is == Kind::Rock ? part.Get(P::Width) * 0.5f * largest->Scale : base.Radius;
				out.Grips.push_back({ part.Id, base.Position * recipe.Size, Unit(tip.Position - base.Position, base.Along), base.Side, length * recipe.Size, wide * recipe.Size });
			}
			for (size_t s = surfaces; s < out.Surfaces.size(); s++) if (part.Is == Kind::Leaf || part.Is == Kind::Stem) LightCrown(part, out.Surfaces[s]);
			for (size_t s = surfaces; s < out.Surfaces.size(); s++) MakeFar(part, out.Surfaces[s], s, pieces[p]);
			if (part.Is == Kind::Stem && part.On == 0)
				for (const Piece& one : pieces[p]) {
					const size_t step = std::max<size_t>(1, one.Line.size() / 8);
					for (size_t i = 0; i + 1 < one.Line.size(); i += step) {
						const Station &a = one.Line[i], &b = one.Line[std::min(i + step, one.Line.size() - 1)];
						out.Trunks.push_back({ a.Position * recipe.Size, b.Position * recipe.Size, a.Radius * recipe.Size, b.Radius * recipe.Size, part.Id });
					}
				}
		}

		std::erase_if(out.Surfaces, [&](const Surface& s) {
			for (size_t p = 0; p < recipe.Parts.size(); p++) if (recipe.Parts[p].Id == s.Part) return hidden[p] || s.Indices.empty();
			return true;
		});
		out.Min = glm::vec3(FLT_MAX); out.Max = glm::vec3(-FLT_MAX);
		for (Surface& s : out.Surfaces) {
			const Part* part = recipe.Find(s.Part);
			const bool rock = part->Is == Kind::Rock || part->Is == Kind::Crystal;
			for (size_t i = 0; i < s.Vertices.size(); i++) {
				Vertex& v = s.Vertices[i];
				v.Position *= recipe.Size;
				if (rock) v.Color.g *= part->Is == Kind::Rock ? recipe.Size : 1.0f;
				else { v.Color.r *= recipe.Size; if (part->Is != Kind::Stem) v.Color.b *= recipe.Size; }
				if (part->Is == Kind::Stem) v.TexCoords1.y *= recipe.Size;
				if (i >= s.Near) continue;   // (from far, leaves are larger)
				out.Min = glm::min(out.Min, v.Position);
				out.Max = glm::max(out.Max, v.Position);
			}
			for (MeshLods::Level& level : s.Far.Levels) level.Error *= recipe.Size;
			Tangents(s);
			out.Triangles += s.Indices.size() / 3;
		}
		for (glm::vec3& p : out.Walls) p *= recipe.Size;
		if (out.Surfaces.empty()) out.Min = out.Max = glm::vec3(0.0f);
		return out;
	}

}
