#include "stpch.h"
#include "SurfacePick.h"

#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex::SurfacePick {

	namespace {
		// Boxes of the meshes, once each: they say at once that most of a scene is not under the mouse
		struct Box { glm::vec3 Min{ std::numeric_limits<float>::max() }, Max{ std::numeric_limits<float>::lowest() }; size_t Vertices = 0; };
		const Box& BoxOf(const Ref<Mesh>& mesh) {
			static std::unordered_map<const Mesh*, std::pair<std::weak_ptr<Mesh>, Box>> boxes;
			auto& [owner, box] = boxes[mesh.get()];
			if (owner.lock() == mesh && box.Vertices == mesh->GetVertices().size()) return box;
			owner = mesh;
			box = {};
			box.Vertices = mesh->GetVertices().size();
			for (const Vertex& v : mesh->GetVertices()) { box.Min = glm::min(box.Min, v.Position); box.Max = glm::max(box.Max, v.Position); }
			return box;
		}

		bool Crosses(const Box& box, const glm::vec3& origin, const glm::vec3& direction, float limit) {
			float enter = 0.0f, leave = limit;
			for (int a = 0; a < 3; a++) {
				if (std::abs(direction[a]) < 1e-12f) {
					if (origin[a] < box.Min[a] || origin[a] > box.Max[a]) return false;
					continue;
				}
				float t0 = (box.Min[a] - origin[a]) / direction[a], t1 = (box.Max[a] - origin[a]) / direction[a];
				if (t0 > t1) std::swap(t0, t1);
				enter = std::max(enter, t0);
				leave = std::min(leave, t1);
				if (enter > leave) return false;
			}
			return true;
		}

		// Distance along the ray, in lengths of `d`
		bool Triangle(const glm::vec3& o, const glm::vec3& d, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float& t) {
			const glm::vec3 ab = b - a, ac = c - a, p = glm::cross(d, ac);
			const float det = glm::dot(ab, p);
			if (std::abs(det) < 1e-14f) return false;
			const glm::vec3 s = (o - a) / det;
			const float u = glm::dot(s, p);
			if (u < 0.0f || u > 1.0f) return false;
			const glm::vec3 q = glm::cross(s, ab);
			const float v = glm::dot(d, q);
			if (v < 0.0f || u + v > 1.0f) return false;
			t = glm::dot(ac, q);
			return t > 1e-4f;
		}
	}

	std::optional<Hit> Pick(Scene& scene, const ViewportProjection::Ray& ray, const std::unordered_set<uint32_t>& skip) {
		float best = std::numeric_limits<float>::max();
		std::optional<Hit> hit;
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, MeshComponent>()) {
			Entity entity{ id, &scene };
			if (skip.count(static_cast<uint32_t>(id)) || scene.IsHidden(id) || entity.HasComponent<AnimatorComponent>()) continue;
			const auto& mesh = entity.GetComponent<MeshComponent>();
			if (!mesh.MeshModel) continue;
			const glm::mat4 world = scene.GetWorldTransform(entity);
			if (std::abs(glm::determinant(glm::mat3(world))) < 1e-12f) continue;
			const glm::mat4 local = glm::inverse(world);
			// (not normalized: distances stay those of the world)
			const glm::vec3 origin(local * glm::vec4(ray.Origin, 1.0f)), direction(local * glm::vec4(ray.Direction, 0.0f));
			for (const Ref<Mesh>& part : mesh.MeshModel->GetMeshes()) {
				if (!part || !Crosses(BoxOf(part), origin, direction, best)) continue;
				const auto& v = part->GetVertices();
				const auto& indices = part->GetIndices();
				for (size_t i = 0; i + 2 < indices.size(); i += 3) {
					const glm::vec3 &a = v[indices[i]].Position, &b = v[indices[i + 1]].Position, &c = v[indices[i + 2]].Position;
					float t = 0.0f;
					if (!Triangle(origin, direction, a, b, c, t) || t >= best) continue;
					best = t;
					glm::vec3 normal = glm::transpose(glm::mat3(local)) * glm::cross(b - a, c - a);
					normal = glm::length(normal) > 0.0f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
					hit = Hit{ ray.Origin + ray.Direction * t, glm::dot(normal, ray.Direction) > 0.0f ? -normal : normal, entity };
				}
			}
		}
		return hit;
	}

	Patch::Patch(Scene& scene, const glm::vec3& center, float radius, const std::unordered_set<uint32_t>& skip) {
		const glm::vec3 low = center - radius, high = center + radius;
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, MeshComponent>()) {
			Entity entity{ id, &scene };
			if (skip.count(static_cast<uint32_t>(id)) || scene.IsHidden(id) || entity.HasComponent<AnimatorComponent>()) continue;
			const auto& mesh = entity.GetComponent<MeshComponent>();
			if (!mesh.MeshModel) continue;
			const glm::mat4 world = scene.GetWorldTransform(entity);
			if (std::abs(glm::determinant(glm::mat3(world))) < 1e-12f) continue;
			// The box of the patch as the mesh sees it
			const glm::mat4 local = glm::inverse(world);
			const glm::vec3 middle(local * glm::vec4(center, 1.0f));
			glm::vec3 half(0.0f);
			for (int a = 0; a < 3; a++) half += glm::abs(glm::vec3(local[a])) * radius;
			for (const Ref<Mesh>& part : mesh.MeshModel->GetMeshes()) {
				if (!part) continue;
				const Box& box = BoxOf(part);
				if (glm::any(glm::lessThan(box.Max, middle - half)) || glm::any(glm::greaterThan(box.Min, middle + half))) continue;
				const auto& v = part->GetVertices();
				const auto& indices = part->GetIndices();
				for (size_t i = 0; i + 2 < indices.size(); i += 3) {
					const glm::vec3 &a = v[indices[i]].Position, &b = v[indices[i + 1]].Position, &c = v[indices[i + 2]].Position;
					if (glm::any(glm::lessThan(glm::max(a, glm::max(b, c)), middle - half)) || glm::any(glm::greaterThan(glm::min(a, glm::min(b, c)), middle + half))) continue;
					const Face face{ glm::vec3(world * glm::vec4(a, 1.0f)), glm::vec3(world * glm::vec4(b, 1.0f)), glm::vec3(world * glm::vec4(c, 1.0f)), entity };
					if (glm::any(glm::lessThan(glm::max(face.A, glm::max(face.B, face.C)), low)) || glm::any(glm::greaterThan(glm::min(face.A, glm::min(face.B, face.C)), high))) continue;
					m_Faces.push_back(face);
				}
			}
		}
	}

	std::optional<Hit> Patch::Cast(const ViewportProjection::Ray& ray, float limit) const {
		std::optional<Hit> hit;
		float best = limit;
		for (const Face& f : m_Faces) {
			float t = 0.0f;
			if (!Triangle(ray.Origin, ray.Direction, f.A, f.B, f.C, t) || t >= best) continue;
			best = t;
			glm::vec3 normal = glm::cross(f.B - f.A, f.C - f.A);
			normal = glm::length(normal) > 0.0f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
			hit = Hit{ ray.Origin + ray.Direction * t, glm::dot(normal, ray.Direction) > 0.0f ? -normal : normal, f.Of };
		}
		return hit;
	}

	glm::vec3 PickOrGround(Scene& scene, const ViewportProjection& projection, const glm::vec2& pixel, float height, const std::unordered_set<uint32_t>& skip) {
		const ViewportProjection::Ray ray = projection.ScreenToRay(pixel);
		if (const auto hit = Pick(scene, ray, skip)) return hit->Point;
		const auto ground = projection.ScreenToPlane(pixel, glm::vec3(0.0f, height, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		return ground && glm::length(*ground - ray.Origin) < 500.0f ? *ground : ray.Origin + ray.Direction * 5.0f;
	}

}
