// Nature: every preset builds something sound, the same recipe gives the same thing, and its file keeps it
#include "../Suite.h"
#include "stpch.h"
#include "Nature/Builder.h"
#include "Nature/Presets.h"
#include "Nature/Hair.h"
#include "Nature/HairPresets.h"
#include "Nature/Solid.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <set>

namespace Suite_Nature {

	using namespace Lunex;
	using namespace Lunex::Nature;

	int g_Pass = 0, g_Fail = 0;
	void Check(bool ok, const std::string& what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what.c_str());
	}

	Recipe Again(const Recipe& r) {
		YAML::Emitter out;
		Write(out, r);
		return Read(YAML::Load(out.c_str()));
	}
	bool Same(const Shape& a, const Shape& b) {
		if (a.Triangles != b.Triangles || a.Surfaces.size() != b.Surfaces.size()) return false;
		for (size_t s = 0; s < a.Surfaces.size(); s++) {
			if (a.Surfaces[s].Vertices.size() != b.Surfaces[s].Vertices.size()) return false;
			for (size_t i = 0; i < a.Surfaces[s].Vertices.size(); i++) if (glm::distance(a.Surfaces[s].Vertices[i].Position, b.Surfaces[s].Vertices[i].Position) > 1e-6f) return false;
		}
		return true;
	}
	// How much of a surface has its triangles looking where its normals say
	float Agree(const Surface& s) {
		double right = 0.0, all = 0.0;
		for (size_t i = 0; i + 2 < s.Indices.size(); i += 3) {
			const Vertex &a = s.Vertices[s.Indices[i]], &b = s.Vertices[s.Indices[i + 1]], &c = s.Vertices[s.Indices[i + 2]];
			const glm::vec3 n = glm::cross(b.Position - a.Position, c.Position - a.Position);
			const float area = glm::length(n);
			all += area;
			if (glm::dot(n, a.Normal + b.Normal + c.Normal) > 0.0f) right += area;
		}
		return all > 0.0 ? static_cast<float>(right / all) : 1.0f;
	}
	glm::vec3 Unit3(const glm::vec3& v) { return v / std::max(glm::length(v), 1e-9f); }
	float Volume(const Surface& s) {
		double v = 0.0;
		for (size_t i = 0; i + 2 < s.Indices.size(); i += 3) v += glm::dot(s.Vertices[s.Indices[i]].Position, glm::cross(s.Vertices[s.Indices[i + 1]].Position, s.Vertices[s.Indices[i + 2]].Position)) / 6.0f;
		return static_cast<float>(v);
	}

	int Run() {
		const char* folder = std::getenv("NATURE_OBJ");   // (to look at them)
		for (const Preset& preset : Presets()) {
			const Recipe r = preset.Make();
			const std::string name = preset.Name;
			const auto start = std::chrono::steady_clock::now();
			const Shape shape = Build(r);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			const glm::vec3 size = shape.Max - shape.Min;
			printf("%-18s %8zu triangles %7.1f ms   %.2f x %.2f x %.2f m, from %.2f\n", preset.Name, shape.Triangles, ms, size.x, size.y, size.z, shape.Min.y);
			Check(shape.Triangles > 0 && shape.Triangles < 3'000'000, name + ": a sensible number of triangles");
			Check(shape.Warning.empty(), name + ": whole");
			Check(shape.Min.y < 0.12f * size.y, name + ": it does not float");
			Check(shape.Surfaces.size() >= static_cast<size_t>(std::count_if(r.Parts.begin(), r.Parts.end(), [](const Part& one) { return !one.Hidden; })), name + ": every part gives something");
			for (const Surface& s : shape.Surfaces) {
				const std::string part = name + " / " + r.Find(s.Part)->Name;
				bool sound = true, unit = true;
				for (const Vertex& v : s.Vertices) {
					sound = sound && std::isfinite(v.Position.x + v.Position.y + v.Position.z + v.TexCoords.x + v.TexCoords.y + v.Color.r + v.Color.g + v.Color.b + v.Color.a);
					unit = unit && std::abs(glm::length(v.Normal) - 1.0f) < 0.01f && std::abs(glm::length(v.Tangent) - 1.0f) < 0.01f;
				}
				Check(sound, part + ": numbers");
				Check(unit, part + ": normals of length 1");
				for (uint32_t i : s.Indices) if (i >= s.Vertices.size()) { Check(false, part + ": indices"); break; }
				if (!s.Far.Levels.empty()) {
					// From far it covers what it does from near, with fewer triangles each time
					const auto area = [&](const uint32_t* list, size_t count) {
						double sum = 0.0;
						for (size_t i = 0; i + 2 < count; i += 3) sum += 0.5 * glm::length(glm::cross(s.Vertices[list[i + 1]].Position - s.Vertices[list[i]].Position, s.Vertices[list[i + 2]].Position - s.Vertices[list[i]].Position));
						return sum;
					};
					const double whole = area(s.Indices.data(), s.Indices.size());
					size_t last = s.Indices.size() + 1;
					float error = 0.0f;
					for (const MeshLods::Level& level : s.Far.Levels) {
						const double share = area(s.Far.Indices.data() + level.First, level.Count) / whole;
						Check(level.Count < last && level.Error > error, part + ": each level lighter than the last");
						if (share < 0.55 || share > 1.6) printf("  %s: a level of %u triangles covers %.2f\n", part.c_str(), level.Count / 3, share);
						Check(share > 0.4 && share < 2.0, part + ": from far it covers the same");
						last = level.Count; error = level.Error;
					}
				}
				const float agree = Agree(s);
				if (agree < 0.93f) printf("  %s: %.3f of it looks the way of its normals\n", part.c_str(), agree);
				// (what covers a trunk or a stone has the normals of what it covers)
				Check(agree > ((r.Find(s.Part)->Is == Kind::Leaf || r.Find(s.Part)->Is == Kind::Lichen) && r.Find(s.Part)->On ? 0.7f : 0.92f), part + ": triangles that look out");
			}
			Check(Same(shape, Build(r)), name + ": the same twice");
			if (const Recipe back = Again(r); back != r)   // (which of its values)
				for (size_t i = 0; i < std::min(back.Parts.size(), r.Parts.size()); i++) for (const ParamInfo& info : Params())
					if (back.Parts[i].Get(info.Id) != r.Parts[i].Get(info.Id)) printf("  %s, %s: %s is not kept\n", name.c_str(), r.Parts[i].Name.c_str(), info.Key);
			Check(Again(r) == r, name + ": its file keeps it");
			if (folder) {
				YAML::Emitter asset;
				asset << YAML::BeginMap << YAML::Key << "Nature" << YAML::Value << name << YAML::Key << "Recipe" << YAML::Value;
				Write(asset, r);
				asset << YAML::EndMap;
				std::ofstream(std::string(folder) + "/" + name + ".lunature") << asset.c_str();
			}
			if (folder && std::getenv("NATURE_MESH")) {   // (slow: hundreds of MB)
				std::ofstream f(std::string(folder) + "/" + name + ".obj");
				std::ofstream m(std::string(folder) + "/" + name + ".mtl");
				f << "mtllib " << name << ".mtl\n";
				size_t base = 1;
				for (const Surface& s : shape.Surfaces) {
					const glm::vec3 c = glm::pow(r.Find(s.Part)->Colors[s.Of == Skin::Inside ? 2 : 0], glm::vec3(1.0f / 2.2f));
					m << "newmtl m" << base << "\nKd " << c.r << ' ' << c.g << ' ' << c.b << '\n';
					f << "o p" << base << "\nusemtl m" << base << '\n';
					for (const Vertex& v : s.Vertices) f << "v " << v.Position.x << ' ' << v.Position.y << ' ' << v.Position.z << '\n';
					for (const Vertex& v : s.Vertices) f << "vn " << v.Normal.x << ' ' << v.Normal.y << ' ' << v.Normal.z << '\n';
					for (size_t i = 0; i + 2 < s.Indices.size(); i += 3) { f << 'f'; for (int k = 0; k < 3; k++) f << ' ' << s.Indices[i + k] + base << "//" << s.Indices[i + k] + base; f << '\n'; }
					base += s.Vertices.size();
				}
			}
		}

		// Lichens: every kind of them turned on, on the presets that have them
		for (const char* name : { "Holm Oak", "Oak", "Boulder" }) {
			Recipe r = FindPreset(name)->Make();
			for (Part& p : r.Parts) p.Hidden = false;
			const Shape shape = Build(r);
			const std::string of = std::string(name) + " with lichens";
			Check(!shape.Colonies.empty() && shape.Warning.empty(), of + ": they grow");
			size_t lichen = 0;
			for (const Surface& s : shape.Surfaces) if (r.Find(s.Part)->Is == Kind::Lichen) lichen += s.Indices.size() / 3;
			printf("%-18s %8zu triangles of %zu in %zu colonies\n", name, lichen, shape.Triangles, shape.Colonies.size());
			if (std::string_view(name) != "Boulder") Check(lichen * 2 < shape.Triangles - lichen, of + ": at most half as many triangles again");
			bool apart = true;
			for (size_t i = 0; i < shape.Colonies.size(); i++) for (size_t j = i + 1; j < shape.Colonies.size(); j++)
				apart = apart && glm::distance(shape.Colonies[i].At, shape.Colonies[j].At) >= std::max(shape.Colonies[i].Radius, shape.Colonies[j].Radius) * 0.599f;   // (their edges overlap)
			Check(apart, of + ": no colony starts inside of another");
			// On what carries them: the middle of some colonies against every triangle of the rest
			for (size_t i = 0; i < shape.Colonies.size(); i += std::max<size_t>(1, shape.Colonies.size() / 40)) {
				const glm::vec3 at = shape.Colonies[i].At;
				float nearest = FLT_MAX;
				for (const Surface& s : shape.Surfaces) {
					if (r.Find(s.Part)->Is == Kind::Lichen) continue;
					for (size_t t = 0; t + 2 < s.Indices.size() && nearest > 0.03f; t += 3) {
						const glm::vec3 a = s.Vertices[s.Indices[t]].Position, b = s.Vertices[s.Indices[t + 1]].Position, c = s.Vertices[s.Indices[t + 2]].Position;
						const glm::vec3 n = Unit3(glm::cross(b - a, c - a));
						const glm::vec3 p = at - n * glm::dot(at - a, n);
						const bool within = glm::dot(glm::cross(b - a, p - a), n) >= 0.0f && glm::dot(glm::cross(c - b, p - b), n) >= 0.0f && glm::dot(glm::cross(a - c, p - c), n) >= 0.0f;
						const auto edge = [&](const glm::vec3& x, const glm::vec3& y) { return glm::distance(at, x + (y - x) * glm::clamp(glm::dot(at - x, y - x) / std::max(glm::dot(y - x, y - x), 1e-12f), 0.0f, 1.0f)); };
						nearest = std::min(nearest, within ? std::abs(glm::dot(at - a, n)) : std::min({ edge(a, b), edge(b, c), edge(c, a) }));
					}
				}
				Check(nearest <= 0.03f, of + ": a colony on its carrier");
			}
			Check(Same(shape, Build(r)), of + ": the same twice");
		}
		// A smooth joint: nothing of a branch is left inside of the trunk it comes out of
		{
			Recipe r;
			const uint32_t trunk = r.Add(Kind::Stem, "Trunk").Id;
			r.Find(trunk)->Set(P::Length, 3).Set(P::Radius, 0.3f).Set(P::TipRadius, 1).Set(P::Wander, 0).Set(P::Angle, 0).Set(P::AngleEnd, 0).Set(P::AngleVary, 0).Set(P::SizeVary, 0).Set(P::End, StemEnd::Round);
			const uint32_t branch = r.Add(Kind::Stem, "Branch", trunk).Id;
			r.Find(branch)->Set(P::From, 0.5f).Set(P::To, 0.5f).Set(P::Length, 0.5f).Set(P::Radius, 0.4f).Set(P::Wander, 0).Set(P::Angle, 90).Set(P::AngleEnd, 90).Set(P::AngleVary, 0).Set(P::SizeVary, 0);
			const auto inside = [&](float collar) {
				r.Find(branch)->Set(P::Collar, collar);
				const Shape shape = Build(r);
				int many = 0;
				for (const Surface& s : shape.Surfaces) if (s.Part == branch) for (const Vertex& v : s.Vertices) many += glm::length(glm::vec2(v.Position.x, v.Position.z)) < 0.3f * 0.9f;
				return many;
			};
			Check(inside(0.0f) > 0 && inside(1.0f) == 0, "the foot of a branch melts into its trunk");
		}

		// Closed things: their volume is over 0 and the one they should have
		{
			Recipe r;
			r.Add(Kind::Crystal, "Cube").Set(P::Habit, Habit::Cube).Set(P::Length, 2).Set(P::Radius, 1).Set(P::Uneven, 0).Set(P::Sink, 0).Set(P::Angle, 0).Set(P::AngleEnd, 0).Set(P::AngleVary, 0).Set(P::SizeVary, 0);
			Check(std::abs(Volume(Build(r).Surfaces[0]) - 8.0f) < 0.01f, "a cube of 2 m has 8 m3");
			Recipe ball;
			ball.Add(Kind::Body, "Ball").Set(P::Length, 2).Set(P::Width, 2).Set(P::SizeVary, 0).Set(P::AngleVary, 0).Set(P::Detail, 4);
			Check(std::abs(Volume(Build(ball).Surfaces[0]) - 4.18879f) < 0.1f, "a ball");
			Recipe egg;
			egg.Add(Kind::Rock, "Egg").Set(P::Length, 2).Set(P::Width, 2).Set(P::Depth, 2).Set(P::Cuts, 0).Set(P::Rough, 0).Set(P::SizeVary, 0).Set(P::Edge, 1);
			const Shape stone = Build(egg);
			Check(std::abs(Volume(stone.Surfaces[0]) - 4.18879f) < 0.05f, "a rock with nothing is a ball");
			std::map<std::pair<uint32_t, uint32_t>, int> edges;
			const auto& at = stone.Surfaces[0].Indices;
			for (size_t i = 0; i < at.size(); i += 3) for (int k = 0; k < 3; k++) edges[std::minmax(at[i + k], at[i + (k + 1) % 3])]++;
			bool closed = true;
			for (const auto& [edge, count] : edges) closed = closed && count == 2;
			Check(closed, "a rock has no holes in its mesh");
			// Sharp edges stay: a cut through the middle leaves a flat face
			egg.Parts[0].Set(P::Cuts, 6).Set(P::Edge, 0).Set(P::RockForm, RockForm::Shard);
			Check(Volume(Build(egg).Surfaces[0]) < 4.0f, "cuts take stone away");
		}
		// Changing how many leaves there are does not move the branches; another seed does
		{
			Recipe a = FindPreset("Maple Sapling")->Make(), b = a;
			b.Parts.back().Set(P::Amount, 3);
			const Shape sa = Build(a), sb = Build(b);
			Check(sa.Surfaces[1].Vertices.size() == sb.Surfaces[1].Vertices.size() && glm::distance(sa.Surfaces[1].Vertices.back().Position, sb.Surfaces[1].Vertices.back().Position) < 1e-6f, "the branches stay where they were");
			b.Seed = 99;
			Check(!Same(sa, Build(b)), "another seed, another one");
			// The wind takes the leaves with their branch, and never the foot
			float foot = 1.0f, leaf = 0.0f;
			for (const Vertex& v : sa.Surfaces[0].Vertices) if (v.Position.y < 0.05f) foot = std::min(foot, v.Color.r);
			for (const Vertex& v : sa.Surfaces.back().Vertices) leaf = std::max(leaf, v.Color.r + v.Color.b);
			Check(foot == 0.0f && leaf > 0.0f, "what the wind moves");
		}
		// The tree of parts
		{
			Recipe r = FindPreset("Oak")->Make();
			const uint32_t trunk = r.Parts[0].Id, limb = r.Parts[1].Id;
			Check(!r.Move(trunk, limb), "it cannot grow on itself");
			const size_t before = r.Parts.size();
			const uint32_t copy = r.Duplicate(limb);
			Check(copy && r.Parts.size() == before + before - 1, "a copy brings what grows on it");
			std::set<uint32_t> ids;
			for (const Part& p : r.Parts) ids.insert(p.Id);
			Check(ids.size() == r.Parts.size(), "each one with its Id");
			r.Remove(copy);
			Check(r == FindPreset("Oak")->Make(), "removed with all that grew on it");
			r.Remove(trunk);
			Check(r.Parts.empty() && Build(r).Triangles == 0, "nothing left, nothing built");
			int asked = 0;
			const Shape stopped = Build(FindPreset("Oak")->Make(), [&] { return ++asked > 4; });
			Check(stopped.Stopped, "it stops when told");
		}
		// Variations stay in their limits; a broken file does not break it
		{
			for (uint32_t i = 0; i < 12; i++) {
				const Preset& preset = Presets()[i * 7 % Presets().size()];
				const Recipe v = Vary(preset.Make(), 1.0f, i);
				bool in = true;
				for (const Part& p : v.Parts) for (const ParamInfo& info : Params()) in = in && p.Get(info.Id) >= info.Min - 1e-4f && p.Get(info.Id) <= info.Max + 1e-4f;
				Check(in, std::string("a variation of ") + preset.Name + " in its limits");
				Check(Again(v) == v, "its file");
			}
			const Recipe odd = Read(YAML::Load("{Size: .nan, Parts: [{Id: 1, Kind: Stem, On: 2, Values: {Length: 1e9, Nothing: 3, Radius: hello}}, {Id: 2, Kind: Leaf, On: 1}, {Id: 2, Kind: Leaf}, {Kind: Whale}, 7]}"));
			Check(odd.Parts.size() == 2 && odd.Size == 1.0f && odd.Parts[0].Get(P::Length) == Info(P::Length).Max, "an odd file");
			Check(Build(odd).Triangles > 0, "and it still builds");
			Check(Read(YAML::Load("hello")).Parts.empty(), "not a recipe at all");
		}
		// A hollow trunk: the light goes through it, and its walls are what stops things
		{
			Recipe r;
			r.Add(Kind::Stem, "Log").Set(P::Length, 3).Set(P::Radius, 0.4f).Set(P::Angle, 90).Set(P::Hollow, 0.7f).Set(P::Tunnel, 1).Set(P::AngleVary, 0).Set(P::SizeVary, 0).Set(P::Ridges, 0).Set(P::Wander, 0).Set(P::Flare, 0).Set(P::End, StemEnd::Sawn);
			Check(IsOpen(r.Parts[0]), "a log with a tunnel is open");
			const Shape log = Build(r);
			Check(!log.Walls.empty() && log.Walls.size() % 3 == 0, "its walls stop things");
			bool inside = false;
			for (const Surface& s : log.Surfaces) inside = inside || s.Of == Skin::Inside || s.Of == Skin::Bare;
			Check(inside && log.Surfaces.size() > 1, "it has a wall inside");
			// Nothing crosses its middle
			glm::vec3 along = Unit3(log.Trunks.back().To - log.Trunks.front().From), at = (log.Trunks.front().From + log.Trunks.back().To) * 0.5f;
			float nearest = 1e9f;
			for (const Surface& s : log.Surfaces) for (const Vertex& v : s.Vertices) {
				const glm::vec3 d = v.Position - at;
				if (std::abs(glm::dot(d, along)) < 0.4f) nearest = std::min(nearest, glm::length(d - along * glm::dot(d, along)));
			}
			Check(nearest > 0.1f, "nothing in the middle of the tunnel");
			r.Parts[0].Set(P::Open, 0.35f);
			Check(Build(r).Triangles > 0 && Volume(Build(r).Surfaces[0]) < Volume(log.Surfaces[0]), "an opening takes bark away");
		}
		// A model as a part, on the ground and on a trunk; without its file it says so
		{
			auto cube = std::make_shared<Solid>();
			Solid::Slot slot;
			for (int f = 0; f < 6; f++) {
				glm::vec3 n(0.0f), u(0.0f);
				n[f / 2] = f & 1 ? -1.0f : 1.0f; u[(f / 2 + 1) % 3] = 1.0f;
				const glm::vec3 w = glm::cross(n, u);
				const uint32_t first = static_cast<uint32_t>(slot.Vertices.size());
				for (const auto& [a, b] : { std::pair(-1.0f, -1.0f), std::pair(1.0f, -1.0f), std::pair(1.0f, 1.0f), std::pair(-1.0f, 1.0f) }) {
					Vertex v{};
					v.Position = (n + u * a + w * b) * 0.5f + glm::vec3(0, 0.5f, 0); v.Normal = n; v.TexCoords = { a, b };
					slot.Vertices.push_back(v);
				}
				for (uint32_t i : { 0u, 1u, 2u, 0u, 2u, 3u }) { if (slot.Levels.empty()) slot.Levels.emplace_back(); slot.Levels[0].push_back(first + i); }
			}
			cube->Slots.push_back(slot);
			cube->Min = { -0.5f, 0, -0.5f }; cube->Max = { 0.5f, 1, 0.5f }; cube->Triangles = 12;
			KeepSolid("cube", cube);
			Recipe r;
			r.Add(Kind::Stem, "Trunk").Set(P::Length, 4).Set(P::Radius, 0.3f);
			const uint32_t trunk = r.Parts[0].Id;
			r.Add(Kind::Model, "Lantern", trunk).Set(P::Length, 0.5f).Set(P::Amount, 5).Set(P::SizeVary, 0);
			r.Parts[1].Mesh = "cube";
			const Shape with = Build(r);
			const auto lanterns = std::find_if(with.Surfaces.begin(), with.Surfaces.end(), [&](const Surface& s) { return s.Part == r.Parts[1].Id; });
			Check(lanterns != with.Surfaces.end() && lanterns->Indices.size() == 5 * 36, "five models on a trunk");
			Check(lanterns != with.Surfaces.end() && Agree(*lanterns) > 0.99f && with.Warning.empty(), "they look out");
			Check(Again(r) == r, "their file keeps them");
			r.Parts[1].Mesh = "nothing";
			Check(!Build(r).Warning.empty(), "one that is not there says so");

			// Hair on that cube
			HairSkin skin;
			for (const Vertex& v : slot.Vertices) { skin.Positions.push_back(v.Position); skin.Normals.push_back(v.Normal); }
			skin.Indices = slot.Levels[0];
			HairStyle style;
			style.Count = 600; style.Children = 2; style.Gravity = 0; style.Frizz = 0; style.Spread = 0; style.LengthVary = 0; style.ChildRadius = 0;
			const auto grow = [&](const HairStyle& s) { return GrowHair(s, skin, HairRecipe(s, nullptr)); };
			const HairGrowth all = grow(style);
			const auto sound = [&](const HairGrowth& g, const char* what) {
				bool ok = !g.Made.Surfaces.empty() && g.Made.Triangles > 0;
				for (const Surface& s : g.Made.Surfaces) {
					for (const Vertex& v : s.Vertices) ok = ok && std::isfinite(v.Position.x + v.Position.y + v.Position.z + v.Color.r) && std::abs(glm::length(v.Normal) - 1.0f) < 0.01f && std::abs(glm::length(v.Tangent) - 1.0f) < 0.01f;
					for (uint32_t i : s.Indices) ok = ok && i < s.Vertices.size();
					for (uint32_t i : s.Far.Indices) ok = ok && i < s.Vertices.size();
				}
				Check(ok, std::string("hair: ") + what);
			};
			sound(all, "strands");
			Check(all.Made.Triangles == 600 * 3 * 6 * 2 * 2, "hair: as many as asked, with two sides");
			{
				// Seen from any side it is lit as the skin is: what a triangle shows looks out of it, never into it
				const Surface& s = all.Made.Surfaces[0];
				size_t facing = 0, out = 0;
				glm::vec3 low(FLT_MAX), high(-FLT_MAX);
				for (const glm::vec3& p : skin.Positions) { low = glm::min(low, p); high = glm::max(high, p); }
				for (size_t i = 0; i < s.Indices.size(); i += 3) {
					const Vertex &a = s.Vertices[s.Indices[i]], &b = s.Vertices[s.Indices[i + 1]], &c = s.Vertices[s.Indices[i + 2]];
					facing += glm::dot(glm::cross(b.Position - a.Position, c.Position - a.Position), a.Normal) >= -1e-9f;
					const glm::vec3 from = glm::clamp(a.Position, low, high);
					out += glm::dot(a.Normal, a.Position - from) >= -0.02f;
				}
				Check(facing * 100 > s.Indices.size() / 3 * 80 && out * 100 > s.Indices.size() / 3 * 90, "hair: no side of it looks into the skin (" + std::to_string(facing) + ", " + std::to_string(out) + " of " + std::to_string(s.Indices.size() / 3) + ")");
				Check(s.Thin, "hair: strands are not voxels");
			}
			Check(std::abs(all.Made.Max.y - 1.25f) < 0.01f && std::abs(all.Made.Min.y + 0.25f) < 0.01f, "hair: as long as asked");
			Check(Same(all.Made, grow(style).Made), "hair: the same twice");
			Check(all.Made.Surfaces[0].Far.Levels.size() == 3, "hair: levels");
			// Combed by hand
			{
				HairStyle fine = style;
				fine.Children = 0; fine.Gravity = 0.4f;
				auto groom = std::make_shared<HairGroom>(MakeGroom(fine, skin, 200));
				Check(groom->Guides.size() == 200, "comb: guides");
				HairGroom back;
				Check(HairGroom::Decode(groom->Encoded(), back) && back.Guides.size() == 200 && glm::distance(back.Guides[7].Ways[5], groom->Guides[7].Ways[5]) < 1e-3f && std::abs(back.Guides[7].Length - groom->Guides[7].Length) < 1e-3f, "comb: its text");
				Check(!HairGroom::Decode("12", back) && !HairGroom::Decode(std::string(groom->Encoded()).replace(3, 1, "x"), back) && HairGroom::Decode("", back) && back.Guides.empty(), "comb: a wrong text");
				const auto tips = [&](const HairStyle& s) {
					std::vector<glm::vec3> out;
					const HairGrowth g = grow(s);
					for (const Vertex& v : g.Made.Surfaces[0].Vertices) if (v.TexCoords1.y == 1.0f && &v - g.Made.Surfaces[0].Vertices.data() < static_cast<ptrdiff_t>(g.Made.Surfaces[0].Near)) out.push_back(v.Position);
					return out;
				};
				const auto apart = [](const std::vector<glm::vec3>& a, const std::vector<glm::vec3>& b) { float sum = 0.0f; for (size_t i = 0; i < std::min(a.size(), b.size()); i++) sum += glm::distance(a[i], b[i]); return a.size() == b.size() && !a.empty() ? sum / a.size() : 99.0f; };
				const auto before = tips(fine);
				fine.Groom = groom;
				const auto taken = tips(fine);
				Check(apart(before, taken) < 0.03f, "comb: before any brush it is as it was (" + std::to_string(apart(before, taken)) + ")");
				// Brushed towards x
				HairStroke stroke;
				stroke.Lengths = LengthsOf(*groom, fine, skin);
				stroke.Strength = 1.0f;
				stroke.Reaches = [](const glm::vec3& p) { return p.y > 1.0f ? 1.0f : 0.0f; };
				stroke.Moves = [](const glm::vec3&) { return glm::vec3(0.2f, 0.0f, 0.0f); };
				auto combed = std::make_shared<HairGroom>(*groom);
				Check(stroke.Lengths.size() == 200 && Brush(*combed, stroke) && Brush(*combed, stroke) && Brush(*combed, stroke), "comb: a stroke");
				fine.Groom = combed;
				const auto after = tips(fine);
				float moved = 0.0f; int top = 0, below = 0;
				for (size_t i = 0; i < after.size() && i < taken.size(); i++) { if (taken[i].y > 1.1f) { moved += after[i].x - taken[i].x; top++; } below += after[i].y < -0.3f; }
				Check(after.size() == taken.size() && top > 50 && moved / top > 0.08f, "comb: the hair goes with it (" + std::to_string(top ? moved / top : 0.0f) + ")");
				stroke.Tool = Comb::Shorten;
				const float was = combed->Guides[0].Length;
				stroke.Reaches = [](const glm::vec3&) { return 1.0f; };
				for (int i = 0; i < 10; i++) Brush(*combed, stroke);
				Check(combed->Guides[0].Length < was * 0.4f, "comb: cut");
				for (const Comb tool : { Comb::Smooth, Comb::Puff, Comb::Flatten, Comb::Lengthen }) { stroke.Tool = tool; Brush(*combed, stroke); }
				bool good = true;
				for (const HairGuide& g : combed->Guides) for (const glm::vec3& way : g.Ways) good = good && std::abs(glm::length(way) - 1.0f) < 1e-3f && std::isfinite(way.x);
				Check(good, "comb: all the brushes leave it sound");
				stroke.Reaches = [](const glm::vec3&) { return 0.0f; };
				Check(!Brush(*combed, stroke), "comb: a stroke that touches nothing");
			}
			// And its physics
			{
				HairStyle fine = style;
				fine.Children = 0; fine.Length = 0.4f; fine.Gravity = 0.5f;
				HairPhysics physics;
				physics.On = true; physics.Strands = 40; physics.Joints = 5;
				const HairGrowth hung = GrowHair(fine, skin, HairRecipe(fine, nullptr), {}, physics);
				Check(hung.Rig && hung.Rig->Strands.size() == 40 && hung.Rig->Points.size() == 240 && hung.Rig->Skin.size() > 1000, "hair that moves: its strands");
				const Surface& s = hung.Made.Surfaces[0];
				bool tied = hung.Bones.size() == 1 && hung.Bones[0].size() == s.Vertices.size() && hung.Weights[0].size() == s.Vertices.size();
				for (size_t v = 0; tied && v < s.Vertices.size(); v++) {
					float sum = 0.0f;
					for (int k = 0; k < 8; k++) { sum += hung.Weights[0][v][k / 4][k % 4]; tied = tied && hung.Bones[0][v][k / 4][k % 4] >= 0 && hung.Bones[0][v][k / 4][k % 4] < 1 + hung.Rig->Matrices(); }
					tied = tied && std::abs(sum - 1.0f) < 1e-3f;
				}
				Check(tied, "hair that moves: all of it goes with something");
				HairChains chains(hung.Rig);
				HairForces forces;
				const auto run = [&](const glm::mat4& at, float seconds) { for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f) { forces.Time += 1.0f / 60.0f; chains.Step(physics, std::vector<glm::mat4>(40, at), forces, 1.0f / 60.0f); } };
				const auto far = [&](const glm::mat4& at) { float most = 0.0f; for (size_t i = 0; i < chains.Points().size(); i++) most = std::max(most, glm::distance(chains.Points()[i], glm::vec3(at * glm::vec4(hung.Rig->Points[i], 1.0f)))); return most; };
				run(glm::mat4(1.0f), 2.0f);
				Check(far(glm::mat4(1.0f)) < 0.02f, "hair that moves: still, it is as it grew (" + std::to_string(far(glm::mat4(1.0f))) + ")");
				std::vector<glm::mat4> matrices;
				chains.Matrices(matrices);
				float turned = 0.0f;
				for (const glm::mat4& m : matrices) for (int c = 0; c < 4; c++) turned = std::max(turned, glm::length(m[c] - glm::mat4(1.0f)[c]));
				Check(matrices.size() == 200 && turned < 0.15f, "hair that moves: at rest its matrices do nothing (" + std::to_string(turned) + ")");
				// Whatever happens to it, each part is as long as it was
				const auto lengths = [&] { float worst = 0.0f; for (size_t i = 0; i + 1 < chains.Points().size(); i++) if (i % 6 != 5) worst = std::max(worst, std::abs(glm::distance(chains.Points()[i], chains.Points()[i + 1]) / glm::distance(hung.Rig->Points[i], hung.Rig->Points[i + 1]) - 1.0f)); return worst; };
				forces.Wind = { 14.0f, 0.0f, 0.0f };
				run(glm::mat4(1.0f), 1.5f);
				float blown = 0.0f;
				for (size_t i = 5; i < chains.Points().size(); i += 6) blown += (chains.Points()[i].x - hung.Rig->Points[i].x) / 40.0f;
				Check(blown > 0.04f && lengths() < 1e-3f, "hair that moves: the wind takes it (" + std::to_string(blown) + ")");
				size_t inside = 0;
				for (const glm::vec3& p : chains.Points()) inside += std::abs(p.x) < 0.47f && p.y > 0.03f && p.y < 0.97f && std::abs(p.z) < 0.47f;
				Check(inside < 6, "hair that moves: not through the skin (" + std::to_string(inside) + ")");
				forces.Wind = glm::vec3(0.0f);
				// Upside down, a little each frame, it falls to the other side
				glm::mat4 at(1.0f);
				for (int i = 0; i < 90; i++) { at = glm::rotate(glm::mat4(1.0f), glm::radians(2.0f * (i + 1)), glm::vec3(0, 0, 1)); run(at, 1.0f / 61.0f); }
				run(at, 2.0f);
				Check(far(at) > 0.05f && lengths() < 1e-3f, "hair that moves: upside down it falls (" + std::to_string(far(at)) + ")");
				// Left alone it gets still, however long each frame takes: what trembles is never sharp
				const auto trembles = [&](const glm::mat4& tilted, const glm::vec3& gravity, bool even) {
					HairChains alone(hung.Rig);
					HairForces quiet;
					quiet.Gravity = gravity;
					double changed = 0.0;
					std::vector<glm::vec3> speeds(hung.Rig->Points.size(), glm::vec3(0.0f));
					for (int i = 0; i < 480; i++) {
						const float dt = even ? 1.0f / 120.0f : 0.005f + 0.007f * ((i * 7919) % 97) / 96.0f;
						const std::vector<glm::vec3> was = alone.Points();
						alone.Step(physics, std::vector<glm::mat4>(40, tilted), quiet, dt);
						for (size_t k = 0; k < was.size(); k++) {
							const glm::vec3 speed = (alone.Points()[k] - was[k]) / dt;
							if (i >= 360) changed += glm::distance(speed, speeds[k]) / (was.size() * 120.0);
							speeds[k] = speed;
						}
					}
					return static_cast<float>(changed);   // m/s from one frame to the next
				};
				for (const float degrees : { 0.0f, 90.0f, 180.0f }) {
					const glm::mat4 tilted = glm::rotate(glm::mat4(1.0f), glm::radians(degrees), glm::vec3(0, 0, 1));
					const float even = trembles(tilted, glm::vec3(0, -9.81f, 0), true), uneven = trembles(tilted, glm::vec3(0, -9.81f, 0), false);
					printf("  turned %.0f: %.4f m/s, with uneven frames %.4f m/s\n", degrees, even, uneven);
					Check(even < 0.02f && uneven < 0.02f, "hair that moves: it gets still");
				}
				// A host of any size, or its mirror: at rest it is where it grew, and so is what is tied to it
				HairForces none;
				none.Gravity = glm::vec3(0.0f);
				for (const glm::vec3& size : { glm::vec3(10.0f, 0.1f, 10.0f), glm::vec3(-1.0f, 1.0f, 1.0f), glm::vec3(2.0f) }) {
					const glm::mat4 host = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(3, 1, 2)), 0.7f, glm::vec3(0.6f, 0.8f, 0.0f)), size);
					HairChains sized(hung.Rig);
					for (int i = 0; i < 120; i++) sized.Step(physics, std::vector<glm::mat4>(40, host), none, 1.0f / 90.0f);
					float off = 0.0f, tied_ = 0.0f;
					for (size_t i = 0; i < sized.Points().size(); i++) off = std::max(off, glm::distance(sized.Points()[i], glm::vec3(host * glm::vec4(hung.Rig->Points[i], 1.0f))));
					std::vector<glm::mat4> all;
					sized.Matrices(all);
					for (const glm::mat4& m : all) tied_ = std::max(tied_, glm::distance(glm::vec3(m * glm::vec4(0.3f, 1.2f, -0.4f, 1.0f)), glm::vec3(host * glm::vec4(0.3f, 1.2f, -0.4f, 1.0f))));
					Check(off < 0.03f * std::abs(size.x) && tied_ < 0.03f * std::abs(size.x), "hair that moves: on a host of another size (" + std::to_string(off) + ", " + std::to_string(tied_) + ")");
				}
				// The head is hit or turns, and then nothing else happens to it: what moves only fades, whatever its springs
				{
					struct Swing { float First, Most, Last, Apart; };
					const auto swing = [&](float stiffness, float damping, const std::function<glm::mat4(float)>& head, float until) {
						HairPhysics loose = physics;
						loose.Stiffness = stiffness; loose.Damping = damping;
						HairChains hair(hung.Rig);
						HairForces quiet;
						Swing out{};
						std::vector<float> peaks(4, 0.0f);   // of each second
						std::vector<glm::vec3> was;
						const float dt = 1.0f / 60.0f;
						for (int f = 0; f < 60 * 5; f++) {
							was = hair.Points();
							const float t = f * dt;
							hair.Step(loose, std::vector<glm::mat4>(40, head(std::min(t, until))), quiet, dt);
							if (f < 2) continue;
							float energy = 0.0f;
							for (size_t k = 0; k < was.size(); k++) { const glm::vec3 v = (hair.Points()[k] - was[k]) / dt; energy += glm::dot(v, v) / was.size(); }
							if (t > until + dt * 1.5f) { float& peak = peaks[std::min(static_cast<size_t>(t - until), peaks.size() - 1)]; peak = std::max(peak, energy); }
							// How far two strands that grew side by side get from each other
							if (t < until + 1.0f) for (size_t a = 5; a < was.size(); a += 6) {
								float nearest = FLT_MAX; size_t other = a;
								for (size_t b = 5; b < was.size(); b += 6) if (b != a) if (const float d = glm::distance(hung.Rig->Points[a], hung.Rig->Points[b]); d < nearest) { nearest = d; other = b; }
								out.Apart = std::max(out.Apart, std::abs(glm::distance(hair.Points()[a], hair.Points()[other]) - nearest));
							}
						}
						out.First = peaks[0]; out.Last = peaks.back();
						for (size_t i = 1; i < peaks.size(); i++) out.Most = std::max(out.Most, peaks[i] / std::max(peaks[i - 1], 1e-4f));
						return out;
					};
					const auto hit = [](float t) { return glm::translate(glm::mat4(1.0f), glm::vec3(1.5f * t, 0, 0)); };
					const auto turn = [](float t) { return glm::rotate(glm::mat4(1.0f), glm::radians(300.0f) * t, glm::vec3(0, 1, 0)); };
					for (const float stiffness : { 0.1f, 0.35f, 0.9f }) for (const float damping : { 0.0f, 0.35f }) {
						const Swing a = swing(stiffness, damping, hit, 0.4f), b = swing(stiffness, damping, turn, 0.3f);
						printf("  stiff %.2f damp %.2f: hit %.3f -> %.5f (x%.2f) apart %.3f, turn %.3f -> %.5f (x%.2f) apart %.3f\n", stiffness, damping, a.First, a.Last, a.Most, a.Apart, b.First, b.Last, b.Most, b.Apart);
						Check(a.Most < 1.05f && b.Most < 1.05f, "hair that moves: what swings only fades");
						Check(a.Last < 0.02f * a.First + 1e-4f && b.Last < 0.02f * b.First + 1e-4f, "hair that moves: it ends still");
						Check(a.First < 2.25f * 1.5f, "hair that moves: no faster than what hit it");
					}
				}
				// Taken far away at once it does not cross the scene
				run(glm::translate(glm::mat4(1.0f), glm::vec3(500.0f)), 1.0f / 61.0f);
				Check(far(glm::translate(glm::mat4(1.0f), glm::vec3(500.0f))) < 0.01f, "hair that moves: a jump");
			}
			// Tied, in locks, held, and on another head
			{
				HairStyle fine = style;
				fine.Children = 0; fine.Length = 0.3f; fine.Count = 1500;
				HairGroom groom = MakeGroom(fine, skin, 200);
				for (HairGuide& g : groom.Guides) if (g.Root.y > 0.5f) g.Tie = 1;
				HairTie tie;
				tie.Is = Weave::Braid; tie.Point = { 0.0f, 1.1f, 0.0f }; tie.Out = { 0, 1, 0 };
				tie.Path = { glm::vec3(0.1f, 0.15f, 0), glm::vec3(0.4f, 0.1f, 0), glm::vec3(0.7f, -0.1f, 0) };
				tie.Width = 0.05f; tie.Gel = 0.0f;
				groom.Ties = { tie };
				groom.Guides[3].Gel = 1.0f;
				HairGroom back;
				const bool read = HairGroom::Decode(groom.Encoded(), back);
				Check(read && back.Ties == groom.Ties && back.Guides[3].Gel == 1.0f && back.Guides[7].Tie == groom.Guides[7].Tie, "tied: saved and read");
				Check(!HairGroom::Decode(groom.Encoded().substr(0, 40), back) && back.Guides.empty(), "tied: half of it is not read");
				fine.Groom = std::make_shared<HairGroom>(groom);
				HairPhysics physics;
				physics.On = true; physics.Strands = 30; physics.Joints = 6;
				for (const Weave is : { Weave::Loose, Weave::Braid, Weave::Twist, Weave::Dreadlock, Weave::Bun }) {
					auto one = std::make_shared<HairGroom>(groom);
					one->Ties[0].Is = is;
					fine.Groom = one;
					const HairGrowth grown = GrowHair(fine, skin, HairRecipe(fine, nullptr), {}, physics);
					sound(grown, "tied");
					const bool tail = is != Weave::Bun;
					Check(grown.Rig && grown.Rig->Tails.size() == (tail ? 1u : 0u) && grown.Rig->Strands.size() == (tail ? 31u : 30u), "tied: the tail has its strand");
					const float far_ = grown.Made.Max.x;
					Check(tail ? far_ > 0.65f && far_ < 0.95f : far_ < 0.9f, "tied: as far as its tail (" + std::to_string(far_) + ")");
				}
				{	// It hangs, and turns as it goes
					fine.Groom = std::make_shared<HairGroom>(groom);
					const HairGrowth grown = GrowHair(fine, skin, HairRecipe(fine, nullptr), {}, physics);
					HairChains chains(grown.Rig);
					HairForces forces;
					physics.Stiffness = 0.1f;
					const glm::mat4 over = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0, 0, 1));
					for (int f = 0; f < 240; f++) chains.Step(physics, std::vector<glm::mat4>(31, glm::rotate(glm::mat4(1.0f), glm::radians(std::min(f * 1.5f, 90.0f)), glm::vec3(0, 0, 1))), forces, 1.0f / 60.0f);
					const glm::vec3 tip = chains.Points().back(), rigid = glm::vec3(over * glm::vec4(grown.Rig->Points.back(), 1.0f));
					Check(tip.y < rigid.y - 0.1f, "tied: the tail falls (" + std::to_string(tip.y) + " of " + std::to_string(rigid.y) + ")");
					std::vector<glm::mat4> all;
					chains.Matrices(all);
					Check(std::abs(glm::determinant(glm::mat3(all.back())) - 1.0f) < 1e-3f && glm::distance(glm::vec3(all.back() * glm::vec4(grown.Rig->Points.back(), 1.0f)), tip) < 1e-4f, "tied: what goes with it turns and is where it is");
					// With gel on it, it does not
					HairPhysics held = physics;
					auto rig = std::make_shared<HairRig>(*grown.Rig);
					rig->Strands.back().Gel = 1.0f;
					HairChains stiff(rig);
					held.HoldRoot = held.HoldTip = 1.0f;
					for (int f = 0; f < 200; f++) { const glm::mat4 at = glm::rotate(glm::mat4(1.0f), 0.8f * std::sin(f * 0.2f), glm::vec3(0, 0, 1)); stiff.Step(held, std::vector<glm::mat4>(31, at), forces, 1.0f / 60.0f); if (f < 199) continue; float off = 0.0f; for (size_t i = 0; i < stiff.Points().size(); i++) off = std::max(off, glm::distance(stiff.Points()[i], glm::vec3(at * glm::vec4(rig->Points[i], 1.0f)))); Check(off < 0.004f, "held: it goes with the head (" + std::to_string(off) + ")"); }
				}
				HairStyle locks = style;
				locks.Children = 0; locks.Locks = 60; locks.Count = 3000; locks.LockWidth = 0.02f; locks.Length = 0.4f;
				for (const Weave is : { Weave::Dreadlock, Weave::Braid, Weave::Twist, Weave::Loose }) {
					locks.LockIs = is;
					const HairGrowth grown = GrowHair(locks, skin, HairRecipe(locks, nullptr), {}, physics);
					sound(grown, "locks");
					Check(grown.Rig && grown.Rig->Strands.size() == 30 && grown.Rig->Strands[0].Whole, "locks: each one is a strand, while there are enough");
				}
				// Only near its guides
				HairGroom some = MakeGroom(fine, skin, 200);
				const HairSeats seats = SeatsOf(skin, 400);
				Check(seats.Places.size() == 400 && seats.Apart > 0.05f && seats.Apart < 0.2f, "seats all over it");
				RemoveGuides(some, [](const glm::vec3& p, const glm::vec3&) { return p.y > 0.999f ? 0.0f : 1.0f; });
				some.Reach = seats.Apart;
				locks.Locks = 0; locks.Length = 0.01f;
				locks.Groom = std::make_shared<HairGroom>(some);
				const HairGrowth near_ = GrowHair(locks, skin, HairRecipe(locks, nullptr));
				Check(near_.Made.Triangles > 1000 && near_.Made.Min.y > 0.999f - some.Reach - 0.02f, "hair only near its guides (" + std::to_string(near_.Made.Min.y) + ")");
				const int added = AddGuides(some, seats, fine, skin, [](const glm::vec3& p, const glm::vec3&) { return p.y < 0.01f ? 1.0f : 0.0f; });
				Check(added > 20 && AddGuides(some, seats, fine, skin, [](const glm::vec3& p, const glm::vec3&) { return p.y < 0.01f ? 1.0f : 0.0f; }) == 0, "guides where there were none, once");
				// On a head of twice the size, elsewhere
				HairSkin large = skin;
				for (glm::vec3& p : large.Positions) p = p * 2.0f + glm::vec3(5, 1, 0);
				const HairGroom put = Fitted(groom, HeadOf(skin), skin.Meter, large);
				float off = 0.0f;
				for (size_t g = 0; g < put.Guides.size(); g++) off = std::max(off, glm::distance(put.Guides[g].Root, groom.Guides[g].Root * 2.0f + glm::vec3(5, 1, 0)));
				Check(off < 0.1f && std::abs(put.Guides[0].Length / groom.Guides[0].Length - 2.0f) < 0.01f && glm::distance(put.Ties[0].Point, groom.Ties[0].Point * 2.0f + glm::vec3(5, 1, 0)) < 1e-3f, "a combing on another head (" + std::to_string(off) + ")");
			}
			// The ones to start from
			{
				HairSkin ball;
				for (int y = 0; y <= 24; y++) for (int x = 0; x <= 48; x++) {
					const float a = x / 48.0f * 6.2831853f, b = y / 24.0f * 3.1415926f;
					const glm::vec3 n(std::sin(b) * std::sin(a), std::cos(b), std::sin(b) * std::cos(a));
					ball.Positions.push_back(n * 0.1f); ball.Normals.push_back(n);
				}
				for (uint32_t y = 0; y < 24; y++) for (uint32_t x = 0; x < 48; x++) { const uint32_t i = y * 49 + x; ball.Indices.insert(ball.Indices.end(), { i, i + 49, i + 1, i + 1, i + 49, i + 50 }); }
				Check(std::abs(HeadOf(ball).Radius - 0.1f) < 0.012f, "the head of a ball");
				Check(LikelyMeter(0.1f) == 1.0f && LikelyMeter(0.4f) == 1.0f && LikelyMeter(11.0f) == 100.0f && LikelyMeter(115.0f) == 1000.0f && LikelyMeter(0.0f) == 1.0f, "the units of a head");
				{	// The scissors, and a comb that pushes it into the head
					HairGroom groom = *MakeHairDo("Long", ball).Style.Groom;
					const HairSeats seats = SeatsOf(ball, 2000);
					const HairOutside outside(seats, 0.0015f);
					const auto lowest = [&] { float low = 1.0f; for (const HairGuide& g : groom.Guides) for (const glm::vec3& p : PointsOf(g, 0.4f)) low = std::min(low, p.y); return low; };
					HairStroke cut;
					cut.Tool = Comb::Cut;
					cut.Lengths.assign(groom.Guides.size(), 0.4f);
					cut.Outside = std::cref(outside);
					cut.Reaches = [](const glm::vec3& p) { return std::abs(p.y + 0.15f) < 0.02f ? 1.0f : 0.0f; };
					const float was = lowest();
					Brush(groom, cut);
					Check(was < -0.25f && lowest() > -0.17f && lowest() < -0.1f, "scissors: it ends where they pass (" + std::to_string(lowest()) + ")");
					HairStroke comb = cut;
					comb.Tool = Comb::Comb; comb.Strength = 1.0f;
					comb.Reaches = [](const glm::vec3&) { return 1.0f; };
					comb.Moves = [](const glm::vec3& p) { return -p * 0.3f; };
					for (int i = 0; i < 6; i++) Brush(groom, comb);
					float deepest = 1.0f;
					for (const HairGuide& g : groom.Guides) for (const glm::vec3& p : PointsOf(g, 0.4f)) deepest = std::min(deepest, glm::length(p));
					printf("  cut from %.3f to %.3f m, combed inwards: %.4f m from the middle of a head of 0.1\n", was, lowest(), deepest);
					Check(deepest > 0.09f, "combed inwards, it stays out of the head");
				}
				for (const HairPreset& preset : HairPresets()) {
					HairDo made = MakeHairDo(preset.Name, ball);
					const auto begun = std::chrono::steady_clock::now();
					const HairGrowth grown = GrowHair(made.Style, ball, HairRecipe(made.Style, nullptr), {}, made.Physics);
					const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begun).count();
					size_t in = 0;
					for (const Vertex& v : grown.Made.Surfaces.empty() ? std::vector<Vertex>() : grown.Made.Surfaces[0].Vertices) in += glm::length(v.Position) < 0.088f;
					printf("  %-14s %4zu guides %8zu triangles %7.1f ms, %zu strands, down to %.2f m, %zu points inside\n", preset.Name, made.Style.Groom->Guides.size(), grown.Made.Triangles, ms, grown.Rig ? grown.Rig->Strands.size() : 0, grown.Made.Min.y, in);
					sound(grown, preset.Name);
					Check(made.Style.Groom->Guides.size() > 20 && grown.Made.Triangles > 10000 && grown.Made.Triangles < 3'500'000 && in * 50 < grown.Made.Surfaces[0].Vertices.size(), std::string("a hairstyle: ") + preset.Name);
				}
			}
			// A group: only the top face, and half as long
			skin.Density.assign(skin.Positions.size(), 0.0f);
			for (size_t i = 0; i < skin.Positions.size(); i++) if (skin.Normals[i].y > 0.5f) skin.Density[i] = 1.0f;
			skin.Length.assign(skin.Positions.size(), 0.5f);
			const HairGrowth top = grow(style);
			Check(top.Made.Min.y > 0.99f && std::abs(top.Made.Max.y - 1.125f) < 0.01f, "hair: where its groups say, as long as they say");
			// It goes with the bones under it
			skin.Bones.assign(skin.Positions.size(), { glm::ivec4(3, 5, 0, 0), glm::ivec4(0) });
			skin.Weights.assign(skin.Positions.size(), { glm::vec4(0.75f, 0.25f, 0, 0), glm::vec4(0) });
			const HairGrowth boned = grow(style);
			Check(boned.Bones.size() == 1 && boned.Bones[0].size() == boned.Made.Surfaces[0].Vertices.size() && boned.Bones[0].back()[0].x == 3 && std::abs(boned.Weights[0].back()[0].x - 0.75f) < 1e-4f, "hair: bones");
			style.Is = HairShape::Cards; style.Source = "assets/nature/GrassBlade"; style.Width = 1;
			// (from a folder without the assets there is no picture: then it says so, and grows nothing)
			if (const HairGrowth cards = grow(style); cards.Made.Triangles) sound(cards, "cards");
			else Check(!cards.Made.Warning.empty(), "hair: cards without their picture say it");
			style.Source.clear();
			const HairGrowth bare = grow(style);
			Check(bare.Made.Triangles == 0 && !bare.Made.Warning.empty(), "hair: cards without an atlas ask for it");
			style.Is = HairShape::Models; style.Source = "cube"; style.Count = 40;
			const HairGrowth models = grow(style);
			sound(models, "models");
			Check(models.Made.Triangles == 40 * 12 && models.Bones.size() == models.Made.Surfaces.size() && models.Bones[0].size() == models.Made.Surfaces[0].Vertices.size(), "hair: a model on each");
			style.Is = HairShape::Nature; style.Count = 12;
			const Recipe fern = Presets()[3].Make();
			const HairGrowth plants = GrowHair(style, skin, HairRecipe(style, &fern));
			sound(plants, "things of nature");
			style.Count = 0;
			Check(GrowHair(style, skin, HairRecipe(style, &fern)).Made.Triangles == 0, "hair: none");
			Check(GrowHair(style, {}, HairRecipe(style, &fern)).Made.Triangles == 0, "hair: on nothing");
		}
		// Two crossed leaves for one
		{
			Recipe r;
			r.Add(Kind::Leaf, "Card").Set(P::Amount, 4);
			const size_t one = Build(r).Triangles;
			r.Parts[0].Set(P::Cross, 2);
			Check(Build(r).Triangles == one * 2, "crossed leaves");
		}
		// Crown shapes: None is as if there were none, the others keep every leaf inside, and the limits of their numbers hold
		for (const char* name : { "Maple", "Pine" }) {
			const Recipe r = FindPreset(name)->Make();
			Recipe other = r;
			other.Parts[0].Set(P::CrownWidth, 0.05f).Set(P::CrownHeight, 0.05f).Set(P::CrownBase, 60).Set(P::CrownFill, 0).Set(P::CrownRough, 1);
			Check(Same(Build(r), Build(other)), std::string(name) + ": without a crown its numbers change nothing");
		}
		{
			Recipe r = FindPreset("Holm Oak")->Make();
			Part& root = r.Parts[0];
			Check(root.As<CrownShape>(P::Crown) == CrownShape::Dome && root.Get(P::CrownWidth) > root.Get(P::CrownHeight), "crown: the holm oak is a wide dome");
			const auto leaves = [&](const Recipe& of, const Shape& shape, float& wide, float& low, float& high) {
				size_t count = 0;
				wide = 0.0f; low = FLT_MAX; high = -FLT_MAX;
				for (const Surface& s : shape.Surfaces) if (of.Find(s.Part)->Is == Kind::Leaf) for (size_t i = 0; i < s.Near; i++, count++) {
					const glm::vec3 p = s.Vertices[i].Position;
					wide = std::max(wide, std::hypot(p.x, p.z)); low = std::min(low, p.y); high = std::max(high, p.y);
				}
				return count;
			};
			for (int shape = 1; shape <= static_cast<int>(CrownShape::Umbrella); shape++) {
				root.Set(P::Crown, static_cast<float>(shape)).Set(P::CrownWidth, 6).Set(P::CrownHeight, 3).Set(P::CrownBase, 2).Set(P::CrownRough, 0);
				const Shape made = Build(r);
				float wide, low, high;
				const size_t count = leaves(r, made, wide, low, high);
				const std::string of = "crown " + std::to_string(shape);
				if (!(count > 0 && wide < 3.3f && high < 5.3f && low > 1.7f)) printf("  %s: %zu leaf vertices, %.2f wide, %.2f to %.2f\n", of.c_str(), count, wide, low, high);
				Check(count > 0 && wide < 3.3f && high < 5.3f && low > 1.7f, of + ": its leaves are inside");
				Check(Same(made, Build(r)), of + ": the same twice");
			}
			root.Set(P::Crown, CrownShape::Dome).Set(P::CrownWidth, Info(P::CrownWidth).Min).Set(P::CrownHeight, Info(P::CrownHeight).Min).Set(P::CrownFill, 0).Set(P::CrownRough, 1);
			Check(Build(r).Warning.empty(), "crown: the smallest one");
			root.Set(P::CrownWidth, Info(P::CrownWidth).Max).Set(P::CrownHeight, Info(P::CrownHeight).Max).Set(P::CrownBase, Info(P::CrownBase).Max).Set(P::CrownFill, 1);
			const Shape high = Build(r);
			Check(high.Triangles > 0 && std::isfinite(high.Max.y) && std::isfinite(high.Min.x), "crown: the largest one, over all of the tree");
		}
		printf("Nature: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Nature", Run);
}
