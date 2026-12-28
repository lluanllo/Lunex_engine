#include "stpch.h"
#include "NatureGeometry.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Geometry/Conversion/ModelConversion.h"
#include "Grown.h"
#include "Looks.h"
#include "NatureAsset.h"
#include "Project/Project.h"
#include "Scan.h"
#include "Solid.h"

#include <charconv>
#include <filesystem>
#include <mutex>
#include <unordered_map>

namespace Lunex::Nature {

	namespace {
		constexpr size_t kKept = 32;   // geometries

		struct Made { std::shared_ptr<const Geo::GeometrySet> Geometry; uint64_t Used = 0; };
		std::mutex s_Mutex;
		std::unordered_map<std::string, Made> s_Made;
		uint64_t s_Clock = 0;
	}

	bool IsRecipe(const std::string& path) { return path.ends_with(kAssetExtension); }

	uint64_t VersionOf(const std::string& path) {
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(Project::ResolveAssetPath(path), ec);
		return ec ? 0 : static_cast<uint64_t>(time.time_since_epoch().count());
	}

	void OpenModelsOf(const std::string& path) {
		if (!IsRecipe(path) || !VersionOf(path)) return;
		const Ref<NatureAsset> asset = NatureAsset::GetOrLoad(Project::ResolveAssetPath(path));
		if (!asset) return;
		for (const Part& part : asset->Of.Parts) if (part.Is == Kind::Model && !part.Mesh.empty()) OpenSolid(part.Mesh);
	}

	std::shared_ptr<const Geo::GeometrySet> GeometryOf(const std::string& path, int variation, float size, float detail) {
		const uint64_t version = IsRecipe(path) ? VersionOf(path) : 0;
		if (!version) return nullptr;
		const std::string key = path + '|' + std::to_string(version) + '|' + std::to_string(variation) + '|' + std::to_string(size) + '|' + std::to_string(detail);
		{
			std::lock_guard lock(s_Mutex);
			if (const auto it = s_Made.find(key); it != s_Made.end()) { it->second.Used = ++s_Clock; return it->second.Geometry; }
		}
		const Ref<NatureAsset> asset = NatureAsset::Load(Project::ResolveAssetPath(path));
		if (!asset) return nullptr;
		Recipe recipe = asset->Of;
		recipe.Seed += static_cast<uint32_t>(variation) * 7919u;   // (as the Garden)
		recipe.Size *= std::max(size, 0.01f);
		recipe.Detail *= std::max(detail, 0.05f);
		bool whole = true;
		for (const Part& part : recipe.Parts) {
			if (!part.Scan.empty()) OpenScan(part.Scan, Project::ResolveAssetPath(part.Scan));
			whole &= part.Is != Kind::Model || part.Mesh.empty() || FindSolid(part.Mesh);
		}
		const Shape shape = Build(recipe, {});
		std::vector<Geo::ModelConversion::Triangles> parts;
		std::vector<std::string> materials;
		for (const Surface& s : shape.Surfaces) {
			if (s.Indices.empty()) continue;
			// (without the vertices that are only for its levels from far)
			parts.push_back({ s.Vertices.data(), s.Near ? s.Near : s.Vertices.size(), &s.Indices, static_cast<uint32_t>(materials.size()) });
			const Part* part = recipe.Find(s.Part);
			materials.push_back(part && !part->Material.empty() ? part->Material : path + '#' + std::to_string(s.Part) + '/' + std::to_string(static_cast<int>(s.Of)));
		}
		auto set = std::make_shared<Geo::GeometrySet>();
		if (!parts.empty()) set->SetMesh(Geo::ModelConversion::FromTriangles(parts, materials));
		if (!whole) return set;   // (its models may be open the next time)

		std::lock_guard lock(s_Mutex);
		if (s_Made.size() >= kKept) s_Made.erase(std::min_element(s_Made.begin(), s_Made.end(), [](const auto& a, const auto& b) { return a.second.Used < b.second.Used; }));
		s_Made[key] = { set, ++s_Clock };
		return set;
	}

	bool IsLook(const std::string& material) { return material.find(std::string(kAssetExtension) + '#') != std::string::npos; }

	Ref<MaterialAsset> LookAt(const std::string& material) {
		static std::unordered_map<std::string, std::weak_ptr<MaterialAsset>> s_Looks;
		const size_t at = material.rfind('#');
		if (at == std::string::npos) return nullptr;
		const std::string path = material.substr(0, at);
		const std::string key = material + '|' + std::to_string(VersionOf(path));
		if (Ref<MaterialAsset> look = s_Looks[key].lock()) return look;
		std::erase_if(s_Looks, [](const auto& one) { return one.second.expired(); });
		uint32_t id = 0;
		const char* end = material.data() + material.size();
		int skin = 0;
		if (const auto read = std::from_chars(material.data() + at + 1, end, id); read.ptr < end) std::from_chars(read.ptr + 1, end, skin);
		if (skin < 0 || skin > 255) return nullptr;
		const Ref<NatureAsset> asset = NatureAsset::GetOrLoad(Project::ResolveAssetPath(path));
		const Part* part = asset ? asset->Of.Find(id) : nullptr;
		if (!part) return nullptr;
		Ref<MaterialAsset> look = MaterialOf(*part, static_cast<Skin>(skin));
		s_Looks[key] = look;
		return look;
	}

}
