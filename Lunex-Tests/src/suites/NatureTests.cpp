// Nature: every preset builds something sound, the same recipe gives the same thing, and its file keeps it
#include "../Suite.h"
#include "stpch.h"
#include "Nature/Builder.h"
#include "Nature/Presets.h"

#include <yaml-cpp/yaml.h>

#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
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
			Check(shape.Surfaces.size() >= r.Parts.size(), name + ": every part gives something");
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
				Check(agree > 0.93f, part + ": triangles that look out");
			}
			Check(Same(shape, Build(r)), name + ": the same twice");
			Check(Again(r) == r, name + ": its file keeps it");
			if (folder) {
				YAML::Emitter asset;
				asset << YAML::BeginMap << YAML::Key << "Nature" << YAML::Value << name << YAML::Key << "Recipe" << YAML::Value;
				Write(asset, r);
				asset << YAML::EndMap;
				std::ofstream(std::string(folder) + "/" + name + ".lunature") << asset.c_str();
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
		printf("Nature: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Nature", Run);
}
