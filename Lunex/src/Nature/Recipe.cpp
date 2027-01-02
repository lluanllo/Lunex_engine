#include "stpch.h"
#include "Recipe.h"
#include "Chance.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>

namespace Lunex::Nature {

	float Curve::At(float t) const {
		const float x = std::clamp(t, 0.0f, 1.0f) * 4.0f;
		const int i = std::min(static_cast<int>(x), 3);
		const float f = x - i, a = Y[i], b = Y[i + 1];
		// (its slope at a point is 0 at a top or a bottom, so the line never passes over what was drawn)
		auto slope = [&](int k) {
			if (k == 0) return Y[1] - Y[0];
			if (k == 4) return Y[4] - Y[3];
			const float before = Y[k] - Y[k - 1], after = Y[k + 1] - Y[k];
			return before * after <= 0.0f ? 0.0f : 2.0f * before * after / (before + after);
		};
		const float f2 = f * f, f3 = f2 * f;
		return std::max(0.0f, a * (2 * f3 - 3 * f2 + 1) + slope(i) * (f3 - 2 * f2 + f) + b * (3 * f2 - 2 * f3) + slope(i + 1) * (f3 - f2));
	}

	const Part* Recipe::Find(uint32_t id) const {
		for (const Part& p : Parts) if (p.Id == id) return &p;
		return nullptr;
	}
	Part* Recipe::Find(uint32_t id) { return const_cast<Part*>(std::as_const(*this).Find(id)); }

	namespace {
		uint32_t FreeId(const Recipe& r) {
			uint32_t id = 1;
			for (const Part& p : r.Parts) id = std::max(id, p.Id + 1);
			return id;
		}
		// Itself and what grows on it, in order
		std::vector<uint32_t> Family(const Recipe& r, uint32_t id) {
			std::vector<uint32_t> family{ id };
			for (const Part& p : r.Parts) if (p.Id != id && std::find(family.begin(), family.end(), p.On) != family.end()) family.push_back(p.Id);
			return family;
		}
		bool In(const std::vector<uint32_t>& ids, uint32_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

		// Each part after the one it grows on; the ones that hang from nothing (or from each other) go to the ground
		void Sort(std::vector<Part>& parts) {
			std::vector<Part> sorted;
			std::vector<uint32_t> done{ 0 };
			while (!parts.empty()) {
				auto next = std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return In(done, p.On); });
				if (next == parts.end()) { next = parts.begin(); next->On = 0; }
				done.push_back(next->Id);
				sorted.push_back(std::move(*next));
				parts.erase(next);
			}
			parts = std::move(sorted);
		}
	}

	Part& Recipe::Add(Kind kind, const std::string& name, uint32_t on) {
		Part part = MakePart(kind);
		part.Id = FreeId(*this);
		part.On = Find(on) ? on : 0;
		part.Name = name.empty() ? KindName(kind) : name;
		if (part.On && kind != Kind::Lichen) part.Set(P::Place, Find(on)->Is == Kind::Rock || Find(on)->Is == Kind::Crystal || Find(on)->Is == Kind::Model ? Place::Surface : Place::Along);
		Parts.push_back(std::move(part));
		return Parts.back();
	}

	void Recipe::Remove(uint32_t id) {
		const auto family = Family(*this, id);
		std::erase_if(Parts, [&](const Part& p) { return In(family, p.Id); });
	}

	uint32_t Recipe::Duplicate(uint32_t id) {
		if (!Find(id)) return 0;
		const auto family = Family(*this, id);
		std::vector<std::pair<uint32_t, uint32_t>> renamed;
		for (uint32_t one : family) {
			Part copy = *Find(one);
			copy.Id = FreeId(*this);
			renamed.push_back({ one, copy.Id });
			for (const auto& [from, to] : renamed) if (one != id && copy.On == from) { copy.On = to; break; }
			if (one == id) copy.Name += " 2";
			Parts.push_back(std::move(copy));
		}
		return renamed.front().second;
	}

	bool Recipe::Move(uint32_t id, uint32_t on) {
		Part* part = Find(id);
		if (!part || (on && !Find(on)) || In(Family(*this, id), on)) return false;
		part->On = on;
		if (part->Is == Kind::Lichen) {}   // (all over it)
		else if (!on) part->Set(P::Place, Place::Ground);
		else if (part->As<Place>(P::Place) == Place::Ground) part->Set(P::Place, Find(on)->Is == Kind::Rock ? Place::Surface : Place::Along);
		Sort(Parts);
		return true;
	}

	// ------------------------------------------------------------------ file

	namespace {
		void Colour(YAML::Emitter& out, const glm::vec3& c) { out << YAML::Flow << YAML::BeginSeq << c.x << c.y << c.z << YAML::EndSeq; }
		void Line(YAML::Emitter& out, const char* key, const Curve& curve) {
			if (curve == Curve{}) return;
			out << YAML::Key << key << YAML::Value << YAML::Flow << YAML::BeginSeq;
			for (float y : curve.Y) out << y;
			out << YAML::EndSeq;
		}
		bool Finite(float& to, const YAML::Node& from) {
			const float value = from.as<float>(NAN);
			if (!std::isfinite(value)) return false;
			to = value;
			return true;
		}
		Curve ReadLine(const YAML::Node& node) {
			Curve curve;
			if (node && node.IsSequence()) for (size_t i = 0; i < curve.Y.size() && i < node.size(); i++) if (Finite(curve.Y[i], node[i])) curve.Y[i] = std::clamp(curve.Y[i], 0.0f, 4.0f);
			return curve;
		}
	}

	void Write(YAML::Emitter& out, const Recipe& r) {
		out << YAML::BeginMap;
		out << YAML::Key << "Seed" << YAML::Value << r.Seed << YAML::Key << "Size" << YAML::Value << r.Size << YAML::Key << "Detail" << YAML::Value << r.Detail;
		out << YAML::Key << "Parts" << YAML::Value << YAML::BeginSeq;
		for (const Part& p : r.Parts) {
			out << YAML::BeginMap;
			out << YAML::Key << "Id" << YAML::Value << p.Id << YAML::Key << "Name" << YAML::Value << p.Name << YAML::Key << "Kind" << YAML::Value << KindName(p.Is);
			if (p.On) out << YAML::Key << "On" << YAML::Value << p.On;
			if (p.Hidden) out << YAML::Key << "Hidden" << YAML::Value << true;
			// (only what differs from a new one)
			const Part usual = MakePart(p.Is);
			out << YAML::Key << "Values" << YAML::Value << YAML::BeginMap;
			for (const ParamInfo& info : Params())
				if (info.For(p.Is) && p.Get(info.Id) != usual.Get(info.Id)) out << YAML::Key << info.Key << YAML::Value << p.Get(info.Id);
			out << YAML::EndMap;
			Line(out, "Sizes", p.Sizes);
			Line(out, "Profile", p.Profile);
			out << YAML::Key << "Colors" << YAML::Value << YAML::BeginSeq;
			for (const glm::vec3& c : p.Colors) Colour(out, c);
			out << YAML::EndSeq;
			if (!p.Scan.empty()) out << YAML::Key << "Scan" << YAML::Value << p.Scan;
			if (!p.Mesh.empty()) out << YAML::Key << "Mesh" << YAML::Value << p.Mesh;
			if (!p.Material.empty()) out << YAML::Key << "Material" << YAML::Value << p.Material;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq << YAML::EndMap;
	}

	Recipe Read(const YAML::Node& node) {
		Recipe r;
		if (!node || !node.IsMap()) return r;
		r.Seed = node["Seed"].as<uint32_t>(1u);
		if (Finite(r.Size, node["Size"])) r.Size = std::clamp(r.Size, 0.01f, 100.0f);
		if (Finite(r.Detail, node["Detail"])) r.Detail = std::clamp(r.Detail, 0.05f, 4.0f);
		std::vector<uint32_t> used{ 0 };
		if (const YAML::Node parts = node["Parts"]; parts && parts.IsSequence()) for (const YAML::Node& one : parts) {
			if (!one.IsMap()) continue;
			const std::string kind = one["Kind"].as<std::string>("");
			int is = 0;
			while (is < static_cast<int>(Kind::Count) && kind != KindName(static_cast<Kind>(is))) is++;
			if (is == static_cast<int>(Kind::Count)) continue;
			Part p = MakePart(static_cast<Kind>(is));
			p.Id = one["Id"].as<uint32_t>(0u);
			if (In(used, p.Id)) continue;
			used.push_back(p.Id);
			p.On = one["On"].as<uint32_t>(0u);
			p.Name = one["Name"].as<std::string>(p.Name);
			p.Hidden = one["Hidden"].as<bool>(false);
			p.Scan = one["Scan"].as<std::string>("");
			p.Mesh = one["Mesh"].as<std::string>("");
			p.Material = one["Material"].as<std::string>("");
			if (const YAML::Node values = one["Values"]; values && values.IsMap()) for (const auto& v : values)
				if (const ParamInfo* info = FindParam(v.first.as<std::string>("")))
					if (float value; Finite(value, v.second)) p.Set(info->Id, std::clamp(info->Whole ? std::round(value) : value, info->Min, info->Max));
			p.Sizes = ReadLine(one["Sizes"]);
			p.Profile = ReadLine(one["Profile"]);
			if (const YAML::Node colors = one["Colors"]; colors && colors.IsSequence())
				for (size_t i = 0; i < p.Colors.size() && i < colors.size(); i++)
					for (int k = 0; k < 3 && colors[i].IsSequence() && k < static_cast<int>(colors[i].size()); k++)
						if (float value; Finite(value, colors[i][k])) p.Colors[i][k] = std::clamp(value, 0.0f, 1.0f);
			r.Parts.push_back(std::move(p));
		}
		Sort(r.Parts);
		return r;
	}

	Recipe Vary(const Recipe& recipe, float much, uint32_t seed) {
		Recipe r = recipe;
		r.Seed = static_cast<uint32_t>(Mix(seed, recipe.Seed) >> 33);
		for (Part& p : r.Parts) {
			const uint64_t key = Mix(seed, p.Id);
			for (const ParamInfo& info : Params()) {
				const uint32_t q = static_cast<uint32_t>(info.Id);
				// (what it is and where it goes stay, and what it does not have does not appear)
				if (!info.For(p.Is) || !info.Options.empty() || info.Id == P::Detail || info.Id == P::Turn || info.Id == P::From || info.Id == P::To || p.Get(info.Id) == 0.0f) continue;
				const float change = Either(key, q) * much;
				float value = p.Get(info.Id) * std::exp2(change);
				if (info.Id == P::Group) value = p.Get(info.Id);
				p.Set(info.Id, std::clamp(info.Whole ? std::round(value) : value, info.Min, info.Max));
			}
			for (size_t i = 0; i < p.Sizes.Y.size(); i++) p.Sizes.Y[i] = std::min(4.0f, p.Sizes.Y[i] * std::exp2(Either(key, 200 + static_cast<uint32_t>(i)) * much * 0.6f));
			for (size_t c = 0; c < p.Colors.size(); c++) {
				const float light = std::exp2(Either(key, 300 + static_cast<uint32_t>(c)) * much * 0.5f);
				for (int k = 0; k < 3; k++) p.Colors[c][k] = std::clamp(p.Colors[c][k] * light * std::exp2(Either(key, 310 + static_cast<uint32_t>(c) * 4 + k) * much * 0.6f), 0.0f, 1.0f);
			}
		}
		return r;
	}

}
