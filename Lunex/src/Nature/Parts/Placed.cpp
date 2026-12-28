#include "stpch.h"
#include "Pieces.h"
#include "Nature/Solid.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

// 3D models of the project, put where a part says

namespace Lunex::Nature {

	namespace {
		struct Shelf { std::mutex Lock; std::unordered_map<std::string, std::shared_ptr<const Solid>> Solids; };
		Shelf& TheShelf() { static Shelf shelf; return shelf; }
	}

	std::shared_ptr<const Solid> FindSolid(const std::string& path) {
		Shelf& shelf = TheShelf();
		std::scoped_lock lock(shelf.Lock);
		const auto found = shelf.Solids.find(path);
		return found == shelf.Solids.end() ? nullptr : found->second;
	}

	void KeepSolid(const std::string& path, std::shared_ptr<const Solid> solid) {
		Shelf& shelf = TheShelf();
		std::scoped_lock lock(shelf.Lock);
		shelf.Solids[path] = std::move(solid);
	}

	void MakeModel(Workshop& w, const Part& part, const Site& site, std::vector<Piece>& pieces) {
		constexpr size_t kMost = 900'000;   // triangles that all of them may have before they get lighter
		const std::shared_ptr<const Solid> solid = FindSolid(part.Mesh);
		if (!solid) {
			if (w.Out.Warning.empty()) w.Out.Warning = part.Name + (part.Mesh.empty() ? " has no model yet: choose one" : ": its model is not there");
			return;
		}
		const float size = part.Get(P::Length) * site.Scale / solid->Height();
		const bool alone = part.Int(P::Amount) <= 1 && part.On == 0;
		const glm::vec3 y = site.Direction, spun = alone ? glm::vec3(1, 0, 0) : Turned(Across(y), y, Chance(site.Key, 9001) * kTau);
		// (on the ground and on surfaces, turned by chance; along a stem, its front looks where the piece does)
		const bool stem = part.On != 0 && part.As<Place>(P::Place) != Place::Surface;
		const glm::vec3 z = stem ? Unit(site.Face - y * glm::dot(site.Face, y), Across(y)) : glm::cross(Unit(spun - y * glm::dot(spun, y), Across(y)), y), x = glm::cross(y, z);
		const glm::vec3 base = site.Position - y * (part.Get(P::Sink) * solid->Height() * size);
		Piece piece;
		piece.Of = &part;
		piece.Key = site.Key;
		piece.Length = solid->Height() * size;
		piece.Sway = site.Sway;
		piece.Moment = site.Moment;
		piece.Scale = site.Scale;
		const float random = Chance(site.Key, 9002);
		for (size_t i = 0; i < solid->Slots.size(); i++) {
			const Solid::Slot& slot = solid->Slots[i];
			size_t level = 0;
			const size_t many = static_cast<size_t>(std::max(1, part.Int(P::Amount))) * (part.On ? 8 : 1), share = kMost * slot.Levels.front().size() / 3 / std::max<size_t>(solid->Triangles, 1);
			while (level + 1 < slot.Levels.size() && slot.Levels[level].size() / 3 * many > share) level++;
			const size_t index = w.SurfaceOf(part, SkinOf(static_cast<int>(i)));
			Surface& s = w.Out.Surfaces[index];
			if (i == 0) { piece.Surface = index; piece.FirstIndex = s.Indices.size(); }
			// (only the ones that level uses)
			std::vector<uint32_t> now(slot.Vertices.size(), UINT32_MAX);
			for (const uint32_t v : slot.Levels[level]) {
				if (now[v] == UINT32_MAX) {
					Vertex one = slot.Vertices[v];
					const glm::vec3 p = (one.Position - glm::vec3(0.0f, solid->Min.y, 0.0f)) * size, n = one.Normal;
					one.Position = base + x * p.x + y * p.y + z * p.z;
					one.Normal = Unit(x * n.x + y * n.y + z * n.z);
					one.TexCoords1 = { random, p.y / std::max(piece.Length, 1e-5f) };
					one.Color = { site.Sway, site.Moment, 0.0f, 1.0f };
					now[v] = static_cast<uint32_t>(s.Vertices.size());
					s.Vertices.push_back(one);
				}
				s.Indices.push_back(now[v]);
			}
			if (i == 0) piece.IndexCount = s.Indices.size() - piece.FirstIndex;
		}
		const float wide = std::max(solid->Max.x - solid->Min.x, solid->Max.z - solid->Min.z) * size * 0.35f;
		piece.Line = { { base, y, x, wide, 0.0f, 0.0f }, { base + y * piece.Length, y, x, wide * 0.6f, piece.Length, 1.0f } };
		pieces.push_back(std::move(piece));
	}

}
