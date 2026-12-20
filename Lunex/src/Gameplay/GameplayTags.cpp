#include "stpch.h"
#include "GameplayTags.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Utils/TextUtils.h"

#include <algorithm>

namespace Lunex::GameplayTags {

	bool Matches(const std::string& tag, const std::string& wanted) {
		if (wanted.empty() || tag.size() < wanted.size()) return false;
		if (tag.size() > wanted.size() && tag[wanted.size()] != '.') return false;
		return TextUtils::SameNoCase(tag.substr(0, wanted.size()), wanted);
	}

	std::string Clean(const std::string& tag) {
		std::string clean;
		for (const std::string& level : TextUtils::SplitList(tag, '.')) clean += (clean.empty() ? "" : ".") + level;
		std::erase(clean, ',');
		return clean;
	}

	bool Has(Entity e, const std::string& wanted) {
		if (!e || !e.HasComponent<GameplayTagsComponent>()) return false;
		const auto& tags = e.GetComponent<GameplayTagsComponent>().Tags;
		if (wanted.find(',') == std::string::npos) return std::any_of(tags.begin(), tags.end(), [&](const std::string& t) { return Matches(t, wanted); });
		for (const std::string& one : TextUtils::SplitList(wanted))
			if (std::any_of(tags.begin(), tags.end(), [&](const std::string& t) { return Matches(t, one); })) return true;
		return false;
	}

	bool Add(Entity e, const std::string& tag) {
		const std::string clean = Clean(tag);
		if (!e || clean.empty()) return false;
		if (!e.HasComponent<GameplayTagsComponent>()) e.AddComponent<GameplayTagsComponent>();
		auto& tags = e.GetComponent<GameplayTagsComponent>().Tags;
		if (std::any_of(tags.begin(), tags.end(), [&](const std::string& t) { return TextUtils::SameNoCase(t, clean); })) return false;
		tags.push_back(clean);
		return true;
	}

	bool Remove(Entity e, const std::string& wanted) {
		if (!e || !e.HasComponent<GameplayTagsComponent>()) return false;
		return std::erase_if(e.GetComponent<GameplayTagsComponent>().Tags, [&](const std::string& t) { return Matches(t, wanted); }) > 0;
	}

	std::vector<Entity> Find(Scene& scene, const std::string& wanted) {
		std::vector<Entity> found;
		for (auto h : scene.GetAllEntitiesWith<GameplayTagsComponent>()) if (Entity e{ h, &scene }; Has(e, wanted)) found.push_back(e);
		return found;
	}

	Entity Nearest(Scene& scene, const std::string& wanted, const glm::vec3& to, float radius, Entity except) {
		Entity best;
		float closest = radius > 0.0f ? radius : std::numeric_limits<float>::max();
		for (Entity e : Find(scene, wanted)) {
			if (e == except) continue;
			const float d = glm::distance(glm::vec3(scene.GetWorldTransform(e)[3]), to);
			if (d <= closest) { closest = d; best = e; }
		}
		return best;
	}

	std::vector<std::string> Used(Scene& scene) {
		std::vector<std::string> all;
		auto view = scene.GetAllEntitiesWith<GameplayTagsComponent>();
		for (auto h : view) { const auto& tags = Entity{ h, &scene }.GetComponent<GameplayTagsComponent>().Tags; all.insert(all.end(), tags.begin(), tags.end()); }
		std::sort(all.begin(), all.end());
		all.erase(std::unique(all.begin(), all.end()), all.end());
		return all;
	}

}
