#include "stpch.h"
#include "Grown.h"
#include "Hair.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"
#include "Looks.h"
#include "NatureAsset.h"
#include "Scan.h"
#include "Solid.h"
#include "Project/Project.h"
#include "Renderer/Lod/MeshVoxels.h"
#include "Resources/Mesh/Model.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Lunex::Nature {

	void SolidOf(const Recipe& recipe, const Shape& shape, std::vector<glm::vec3>& points, std::vector<uint32_t>& indices) {
		constexpr float kThin = 0.04f;   // meters: what is thinner gives way
		constexpr int kSides = 7;
		for (const Segment& s : shape.Trunks) {
			if (const Part* part = recipe.Find(s.Part); !shape.Walls.empty() && part && IsOpen(*part)) continue;   // (its walls)
			if (std::max(s.RadiusFrom, s.RadiusTo) < kThin || glm::distance(s.From, s.To) < 1e-4f) continue;
			const glm::vec3 along = glm::normalize(s.To - s.From), side = glm::normalize(std::abs(along.y) > 0.9f ? glm::cross(along, glm::vec3(1, 0, 0)) : glm::cross(along, glm::vec3(0, 1, 0))), other = glm::cross(along, side);
			const uint32_t first = static_cast<uint32_t>(points.size());
			for (int i = 0; i < kSides; i++) {
				const float a = glm::two_pi<float>() * i / kSides;
				const glm::vec3 away = side * std::cos(a) + other * std::sin(a);
				points.push_back(s.From + away * s.RadiusFrom);
				points.push_back(s.To + away * std::max(s.RadiusTo, kThin * 0.5f));
			}
			for (uint32_t i = 0; i < kSides; i++) {
				const uint32_t a = first + i * 2, b = first + (i + 1) % kSides * 2;
				indices.insert(indices.end(), { a, b, a + 1, b, b + 1, a + 1 });
			}
			for (uint32_t i = 1; i + 1 < kSides; i++) { indices.insert(indices.end(), { first, first + (i + 1) * 2, first + i * 2 }); indices.insert(indices.end(), { first + 1, first + i * 2 + 1, first + (i + 1) * 2 + 1 }); }
		}
		for (const glm::vec3& p : shape.Walls) { indices.push_back(static_cast<uint32_t>(points.size())); points.push_back(p); }
		for (const Surface& s : shape.Surfaces) {
			const Part* part = recipe.Find(s.Part);
			if (!part || part->Is != Kind::Rock && part->Is != Kind::Model || part->Is == Kind::Model && part->On != 0 || part->Get(P::Length) * recipe.Size < 0.12f) continue;
			const uint32_t first = static_cast<uint32_t>(points.size());
			for (const Vertex& v : s.Vertices) points.push_back(v.Position);
			for (uint32_t i : s.Indices) indices.push_back(first + i);
		}
	}

	void OpenAll(const Recipe& recipe) {
		for (const Part& part : recipe.Parts) {
			if (!part.Scan.empty()) OpenScan(part.Scan, Project::ResolveAssetPath(part.Scan));
			if (part.Is == Kind::Model && !part.Mesh.empty()) OpenSolid(part.Mesh);
		}
	}

	// Bare wood is seen against the sky, twig by twig: as voxels it would be rows of dots
	static bool HasLeaves(const Recipe& recipe, uint32_t stem) {
		for (const Part& leaf : recipe.Parts) {
			if (leaf.Is != Kind::Leaf || leaf.As<Place>(P::Place) == Place::Surface) continue;
			const Part* on = recipe.Find(leaf.On);
			for (size_t i = 0; on && i < recipe.Parts.size(); i++) { if (on->Id == stem) return true; on = recipe.Find(on->On); }
		}
		return false;
	}

	Ref<Grown> Finish(const Recipe& recipe, Shape&& shape, const Grown* before) {
		auto grown = CreateRef<Grown>();
		SolidOf(recipe, shape, grown->SolidPoints, grown->SolidIndices);
		grown->Trunks = std::move(shape.Trunks);
		grown->Grips = std::move(shape.Grips);
		grown->Pieces = std::move(shape.Pieces);
		grown->Min = shape.Min;
		grown->Max = shape.Max;
		grown->Triangles = shape.Triangles;
		grown->Warning = std::move(shape.Warning);
		std::vector<Ref<Mesh>> meshes;
		std::vector<uint32_t> slots;
		for (const Surface& s : shape.Surfaces) {
			const Part* part = recipe.Find(s.Part);
			if (!part || s.Indices.empty()) continue;
			meshes.push_back(CreateRef<Mesh>(s.Vertices, s.Indices));
			if (s.Thin) meshes.back()->SetStrands();
			if (!s.Far.Levels.empty()) {
				meshes.back()->SetLods(CreateRef<MeshLods>(s.Far));
				// (its first level says how large its pieces are)
				const std::shared_ptr<const Scan> scan = FindScan(part->Scan);
				const bool stem = part->Is == Kind::Stem;
				if (!s.Thin && part->Is != Kind::Lichen && (!stem || HasLeaves(recipe, part->Id))) meshes.back()->SetFoliage(CreateRef<Foliage>(Foliage{ s.Far.Levels.front().Error * (stem ? 6.0f : 2.5f), scan && scan->Mask ? scan->Cover : 1.0f, stem ? 1.6f : 1.0f }));
			}
			slots.push_back(static_cast<uint32_t>(slots.size()));
			// (the colors of rocks and crystals say something else)
			if (part->Is != Kind::Rock && part->Is != Kind::Crystal && std::any_of(s.Vertices.begin(), s.Vertices.end(), [](const Vertex& v) { return v.Color.r > 1e-4f || v.Color.b > 1e-4f; })) {
				meshes.back()->SetSways();
				grown->Sways = true;
			}
			grown->Parts.push_back({ s.Part, s.Of });
			Ref<MaterialAsset> material;
			if (before && part->Material.empty() && part->Is != Kind::Model)
				for (size_t i = 0; i < before->Parts.size(); i++)
					if (before->Parts[i] == grown->Parts.back() && before->Materials[i] && before->Materials[i]->GetPath().empty()) { material = before->Materials[i]; SetLook(*material, *part, s.Of); }
			grown->Materials.push_back(material ? material : MaterialOf(*part, s.Of));
		}
		if (!meshes.empty()) grown->Shown = Model::CreateFromMeshes(std::move(meshes), std::move(slots));
		return grown;
	}

	Ref<Grown> Finish(HairGrowth&& growth, const Grown* before) {
		std::vector<std::pair<uint32_t, Skin>> surfaces;
		for (const Surface& s : growth.Made.Surfaces) surfaces.push_back({ s.Part, s.Of });
		Ref<Grown> grown = Finish(growth.Of, std::move(growth.Made), before);
		if (!grown->Shown || growth.Bones.empty()) return grown;
		const auto& meshes = grown->Shown->GetMeshes();
		for (size_t m = 0; m < meshes.size(); m++) {
			const size_t s = std::find(surfaces.begin(), surfaces.end(), grown->Parts[m]) - surfaces.begin();
			if (s >= growth.Bones.size() || growth.Bones[s].size() != meshes[m]->GetVertices().size()) continue;
			std::vector<glm::ivec4> ids[2];
			std::vector<glm::vec4> shares[2];
			for (int k = 0; k < 2; k++) {
				for (const auto& one : growth.Bones[s]) ids[k].push_back(one[k]);
				for (const auto& one : growth.Weights[s]) shares[k].push_back(one[k]);
			}
			meshes[m]->SetBoneData(ids[0], shares[0], ids[1], shares[1]);
		}
		return grown;
	}

	std::shared_ptr<Growing> Growing::Start(Recipe recipe) {
		OpenAll(recipe);
		std::shared_ptr<Growing> job(new Growing(std::move(recipe)));
		// (it holds itself alive until it ends, even when nobody waits for it any more)
		if (JobSystem::IsInitialized()) JobSystem::Get().Schedule([job] { job->Run(); }, nullptr, nullptr, JobPriority::Normal);
		else job->Run();
		return job;
	}

	void Growing::Run() {
		if (!m_Stop) m_Shape = Build(m_Recipe, [this] { return m_Stop.load(std::memory_order_relaxed); });
		m_Shape.Stopped |= m_Stop;
		m_Done.store(true, std::memory_order_release);
		m_Done.notify_all();
	}

	Garden& Garden::Get() {
		static Garden garden;
		return garden;
	}

	void Garden::Clear() {
		for (auto& [key, job] : m_Growing) job->Stop();
		m_Growing.clear();
		m_Plants.clear();
	}

	Ref<Grown> Garden::Find(const std::string& path, uint32_t variation, bool wait, bool& failed) {
		constexpr float kLookAgain = 1.0f;   // seconds between looks at the file
		static const auto begun = std::chrono::steady_clock::now();
		const float now = std::chrono::duration<float>(std::chrono::steady_clock::now() - begun).count();
		failed = false;
		if (path.empty()) return nullptr;
		const std::string key = path + '|' + std::to_string(variation);
		Plant& plant = m_Plants[key];
		Ref<Grown> shown = plant.Shown.lock();
		const auto running = m_Growing.find(key);
		if (running == m_Growing.end()) {
			if (shown && plant.Checked >= 0.0f && now - plant.Checked < kLookAgain) return shown;
			plant.Checked = now;
			const auto file = Project::ResolveAssetPath(path);
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(file, ec);
			if (ec) { failed = !shown; return shown; }
			if (shown && time == plant.Time) return shown;
			const Ref<NatureAsset> asset = NatureAsset::GetOrLoad(file);
			if (!asset) { failed = !shown; return shown; }
			plant.Time = time;
			Recipe recipe = asset->Of;
			recipe.Seed += variation * 7919u;
			m_Growing[key] = Growing::Start(std::move(recipe));
		}
		const std::shared_ptr<Growing> job = m_Growing[key];
		if (wait) job->Wait();
		if (!job->IsDone()) return shown;   // (the old one until the new one is ready)
		m_Growing.erase(key);
		if (job->Result().Stopped) return shown;
		if (!job->Result().Warning.empty()) LNX_LOG_WARN("Nature: {0}: {1}", path, job->Result().Warning);
		shown = Finish(job->Of(), std::move(job->Result()));
		plant.Shown = shown;
		return shown;
	}

}
