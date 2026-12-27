#include "stpch.h"
#include "TerrainSystem.h"

#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex {

	namespace {
		using Terrain::TerrainEdit;

		// A world point in the space of a terrain, and how large its units are there
		struct Local {
			glm::vec3 Point;
			float Across, Up;   // metres of one unit
		};
		Local ToLocal(const glm::mat4& world, const glm::vec3& point) {
			const float across = 0.5f * (glm::length(glm::vec3(world[0])) + glm::length(glm::vec3(world[2])));
			return { glm::vec3(glm::inverse(world) * glm::vec4(point, 1.0f)), std::max(across, 1e-6f), std::max(glm::length(glm::vec3(world[1])), 1e-6f) };
		}

		bool Change(Scene& scene, const glm::vec3& point, TerrainEdit::Kind what, float radius, float amount) {
			TerrainSystem::Place place;
			if (!(radius > 0.0f) || !TerrainSystem::Find(scene, point, place)) return false;
			Entity entity{ place.Of, &scene };
			auto& terrain = entity.GetComponent<TerrainComponent>();
			if (terrain.Follows) return false;
			const Local at = ToLocal(scene.GetWorldTransform(entity), point);
			TerrainEdit edit;
			edit.What = what;
			edit.At = { at.Point.x, at.Point.z };
			edit.Radius = radius / at.Across;
			edit.Amount = what == TerrainEdit::Kind::Dig ? amount / at.Up : what == TerrainEdit::Kind::Level ? at.Point.y : amount;
			if (!Terrain::ApplyEdit(terrain.Heights, edit)) return false;
			terrain.Edits.push_back(edit);
			return true;
		}
	}

	bool TerrainSystem::Find(Scene& scene, const glm::vec3& point, Place& out) {
		float nearest = std::numeric_limits<float>::max();
		for (auto e : scene.GetAllEntitiesWith<TerrainComponent>()) {
			Entity entity{ e, &scene };
			const Terrain::Heightfield& heights = entity.GetComponent<TerrainComponent>().Heights;
			const glm::mat4 world = scene.GetWorldTransform(entity);
			const glm::vec3 local = ToLocal(world, point).Point;
			const float half = heights.GetSize() * 0.5f;
			if (!(std::abs(local.x) <= half && std::abs(local.z) <= half)) continue;
			const glm::vec3 surface(world * glm::vec4(local.x, heights.HeightAt({ local.x, local.z }), local.z, 1.0f));
			const float distance = glm::length(surface - point);
			if (distance >= nearest) continue;
			nearest = distance;
			const glm::vec2 sample = heights.LocalToSample({ local.x, local.z });
			const int last = static_cast<int>(heights.GetResolution()) - 1;
			const glm::vec3 normal = heights.NormalAt(std::clamp(static_cast<int>(std::lround(sample.x)), 0, last), std::clamp(static_cast<int>(std::lround(sample.y)), 0, last));
			out = { e, surface, glm::normalize(glm::transpose(glm::inverse(glm::mat3(world))) * normal) };
		}
		return out.Of != entt::null && nearest < std::numeric_limits<float>::max();
	}

	bool TerrainSystem::Dig(Scene& scene, const glm::vec3& point, float radius, float depth) { return depth != 0.0f && Change(scene, point, TerrainEdit::Kind::Dig, radius, depth); }
	bool TerrainSystem::Smooth(Scene& scene, const glm::vec3& point, float radius, float strength) { return strength > 0.0f && Change(scene, point, TerrainEdit::Kind::Smooth, radius, strength); }
	bool TerrainSystem::Level(Scene& scene, const glm::vec3& point, float radius) { return Change(scene, point, TerrainEdit::Kind::Level, radius, 0.0f); }

	void TerrainSystem::Blast(Scene& scene, const glm::vec3& center, float radius) {
		Place place;
		if (!Find(scene, center, place)) return;
		const float craters = Entity{ place.Of, &scene }.GetComponent<TerrainComponent>().Craters;
		// What the ground cuts of its sphere
		const float over = glm::dot(center - place.Surface, place.Normal);
		if (craters <= 0.0f || over >= radius) return;
		const float across = std::sqrt(std::max(radius * radius - over * over, 0.0f)) * 0.55f;
		Dig(scene, place.Surface, across, 0.5f * craters * across * std::clamp(1.0f - over / radius, 0.0f, 1.0f));
	}

	void TerrainSystem::OnUpdate(Timestep, SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<TerrainComponent, MeshComponent>()) {
			auto& terrain = registry.get<TerrainComponent>(e);
			auto& mesh = registry.get<MeshComponent>(e);
			const bool rebuilt = terrain.Mesh.Update(terrain.Heights, terrain.Heights.TakeDirty());
			const Ref<Model>& model = terrain.Mesh.GetModel();
			// A new mesh always goes in (geometry nodes take it as their input and keep showing their
			// last result meanwhile); otherwise only when the mesh shows something else that nobody generated
			if (rebuilt || (!mesh.Generated && mesh.MeshModel != model)) {
				mesh.MeshModel = model;
				mesh.Generated = false;
			}
		}
	}

}
