#include "stpch.h"
#include "NavGeometry.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Core/JobSystem/JobSystem.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <map>
#include <type_traits>

namespace Lunex::Navigation {

	namespace {
		// A box around the entity: Size times its scale, with its rotation
		NavBox BoxOf(Scene& scene, Entity e, const glm::vec3& size) {
			const glm::mat4 world = scene.GetWorldTransform(e);
			NavBox box;
			box.Center = glm::vec3(world[3]);
			const glm::vec3 scale(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
			for (int i = 0; i < 3; i++) box.Rotation[i] = scale[i] > 1e-6f ? glm::vec3(world[i]) / scale[i] : glm::vec3(0.0f);
			box.Half = glm::abs(size * scale) * 0.5f;
			return box;
		}

		bool Touches(const Model& model, const glm::mat4& world, const glm::vec3& min, const glm::vec3& max) {
			for (const auto& mesh : model.GetMeshes()) {
				glm::vec3 lo, hi;
				Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), lo, hi);
				if (glm::all(glm::lessThanEqual(lo, max)) && glm::all(glm::greaterThanEqual(hi, min))) return true;
			}
			return false;
		}

		struct Collector {
			NavInput& Out;
			glm::vec3 Min, Max;   // of the volumes, a little bigger

			void Triangle(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
				const glm::vec3 lo = glm::min(a, glm::min(b, c)), hi = glm::max(a, glm::max(b, c));
				if (lo.x > Max.x || hi.x < Min.x || lo.y > Max.y || hi.y < Min.y || lo.z > Max.z || hi.z < Min.z) return;
				const int base = static_cast<int>(Out.Vertices.size() / 3);
				for (const glm::vec3* p : { &a, &b, &c }) Out.Vertices.insert(Out.Vertices.end(), { p->x, p->y, p->z });
				// (counter-clockwise seen from above when it faces up, like the meshes)
				Out.Triangles.insert(Out.Triangles.end(), { base, base + 1, base + 2 });
			}

			void Mesh(const Model& model, const glm::mat4& world) {
				// A mirrored transform turns the triangles round
				const bool mirrored = glm::determinant(glm::mat3(world)) < 0.0f;
				for (const auto& part : model.GetMeshes()) {
					const auto& vertices = part->GetVertices();
					const auto& indices = part->GetIndices();
					std::vector<glm::vec3> points(vertices.size());
					for (size_t i = 0; i < vertices.size(); i++) points[i] = glm::vec3(world * glm::vec4(vertices[i].Position, 1.0f));
					for (size_t i = 0; i + 2 < indices.size(); i += 3) {
						if (indices[i] >= points.size() || indices[i + 1] >= points.size() || indices[i + 2] >= points.size()) continue;
						// (which way it faces tells the slope)
						const glm::vec3& a = points[indices[i]];
						const glm::vec3& b = points[indices[i + 1]];
						const glm::vec3& c = points[indices[i + 2]];
						if (mirrored) Triangle(a, c, b); else Triangle(a, b, c);
					}
				}
			}

			void Box(const glm::mat4& transform, const glm::vec3& center, const glm::vec3& half) {
				glm::vec3 c[8];
				for (int i = 0; i < 8; i++)
					c[i] = glm::vec3(transform * glm::vec4(center + glm::vec3((i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z), 1.0f));
				static constexpr int kFaces[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
				for (const auto& f : kFaces) { Triangle(c[f[0]], c[f[1]], c[f[2]]); Triangle(c[f[0]], c[f[2]], c[f[3]]); }
			}
		};

		struct Placed { Ref<Model> Source; glm::mat4 World; };
		// The ground of the scene: what can only be read now goes to `collect`, and the rest comes back for any thread
		std::shared_ptr<std::vector<Placed>> CollectGround(Scene& scene, Collector& collect) {
			// Static meshes: their triangles are for later. (Those that are written in place: now)
			auto placed = std::make_shared<std::vector<Placed>>();
			for (auto id : scene.GetAllEntitiesWith<MeshComponent>()) {
				Entity e{ id, &scene };
				const auto& mesh = e.GetComponent<MeshComponent>();
				if (!mesh.MeshModel || mesh.MeshModel->IsSkinned() || !IsStaticGeometry(e)) continue;
				if (mesh.Generated || e.HasComponent<ClothComponent>() || e.HasComponent<CableComponent>() || e.HasComponent<SoftBodyComponent>() || e.HasComponent<ShapeKeysComponent>() || e.HasComponent<TerrainComponent>()) collect.Mesh(*mesh.MeshModel, scene.GetWorldTransform(e));
				else placed->push_back({ mesh.MeshModel, scene.GetWorldTransform(e) });
			}

			// Box colliders without a mesh (invisible walls, floors)
			for (auto id : scene.GetAllEntitiesWith<BoxCollider3DComponent>()) {
				Entity e{ id, &scene };
				if (e.HasComponent<MeshComponent>() || !IsStaticGeometry(e)) continue;
				const auto& box = e.GetComponent<BoxCollider3DComponent>();
				collect.Box(scene.GetWorldTransform(e), box.Offset, box.HalfExtents);
			}

			// Terrains
			for (auto id : scene.GetAllEntitiesWith<TerrainComponent>()) {
				Entity e{ id, &scene };
				const auto& heights = e.GetComponent<TerrainComponent>().Heights;
				const int resolution = static_cast<int>(heights.GetResolution());
				if (resolution < 2) continue;
				const glm::mat4 world = scene.GetWorldTransform(e);
				// No finer than the cells of the mesh
				const int step = std::max(1, static_cast<int>(0.2f / std::max(heights.GetSpacing(), 1e-4f)));
				auto at = [&](int x, int z) {
					x = std::min(x, resolution - 1); z = std::min(z, resolution - 1);
					const glm::vec2 xz = heights.SampleToLocal(static_cast<float>(x), static_cast<float>(z));
					return glm::vec3(world * glm::vec4(xz.x, heights.At(x, z), xz.y, 1.0f));
				};
				for (int z = 0; z < resolution - 1; z += step)
					for (int x = 0; x < resolution - 1; x += step) {
						const glm::vec3 p00 = at(x, z), p10 = at(x + step, z), p01 = at(x, z + step), p11 = at(x + step, z + step);
						collect.Triangle(p00, p01, p10);
						collect.Triangle(p10, p01, p11);
					}
			}
			return placed;
		}
	}

	bool GatherSettings(Scene& scene, NavSettings& settings) {
		for (auto id : scene.GetAllEntitiesWith<NavMeshVolumeComponent>()) {
			const auto& v = Entity{ id, &scene }.GetComponent<NavMeshVolumeComponent>();
			settings.AgentRadius = std::max(v.AgentRadius, 0.0f);
			settings.AgentHeight = std::max(v.AgentHeight, 0.1f);
			settings.MaxClimb = std::max(v.MaxClimb, 0.0f);
			settings.MaxSlope = v.MaxSlope;
			settings.CellSize = v.CellSize;
			settings.CellHeight = v.CellHeight;
			settings.TileSize = v.TileSize;
			settings.MinRegionArea = std::max(v.MinRegionArea, 0.0f);
			return true;
		}
		return false;
	}

	bool IsStaticGeometry(Entity e) {
		if (e.HasComponent<LooseGroundComponent>()) return false;   // (it lies on the ground)
		if (e.HasComponent<CharacterController3DComponent>() || e.HasComponent<NavAgentComponent>() || e.HasComponent<NavObstacleComponent>()) return false;
		if (e.HasComponent<Rigidbody3DComponent>()) {
			const auto& rb = e.GetComponent<Rigidbody3DComponent>();
			if (rb.Type != Rigidbody3DComponent::BodyType::Static || rb.IsTrigger) return false;
		}
		return true;
	}

	NavBox ObstacleBox(Scene& scene, Entity e) {
		return BoxOf(scene, e, e.GetComponent<NavObstacleComponent>().Size);
	}

	uint64_t InputSignature(Scene& scene) {
		uint64_t hash = 14695981039346656037ull;
		const auto add = [&hash](const auto& value) {
			static_assert(std::is_trivially_copyable_v<std::decay_t<decltype(value)>>);
			const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
			for (size_t i = 0; i < sizeof(value); i++) hash = (hash ^ bytes[i]) * 1099511628211ull;
		};
		const auto place = [&](Entity e) { add(static_cast<uint32_t>(static_cast<entt::entity>(e))); add(scene.GetWorldTransform(e)); };
		for (auto id : scene.GetAllEntitiesWith<NavMeshVolumeComponent>()) { Entity e{ id, &scene }; place(e); add(e.GetComponent<NavMeshVolumeComponent>().Size); }
		for (auto id : scene.GetAllEntitiesWith<MeshComponent>()) {
			Entity e{ id, &scene };
			const auto& model = e.GetComponent<MeshComponent>().MeshModel;
			if (!model || model->IsSkinned() || !IsStaticGeometry(e)) continue;
			place(e);
			// (not the model itself: entities that write into theirs get a copy)
			for (const auto& mesh : model->GetMeshes()) { add(mesh->GetVertices().size()); add(mesh->GetIndices().size()); }
		}
		for (auto id : scene.GetAllEntitiesWith<BoxCollider3DComponent>()) {
			Entity e{ id, &scene };
			if (e.HasComponent<MeshComponent>() || !IsStaticGeometry(e)) continue;
			const auto& box = e.GetComponent<BoxCollider3DComponent>();
			place(e); add(box.Offset); add(box.HalfExtents);
		}
		for (auto id : scene.GetAllEntitiesWith<TerrainComponent>()) place({ id, &scene });
		for (auto id : scene.GetAllEntitiesWith<NavModifierComponent>()) {
			Entity e{ id, &scene };
			const auto& m = e.GetComponent<NavModifierComponent>();
			place(e); add(m.Size); add(m.Cost); add(m.Walkable);
		}
		for (auto id : scene.GetAllEntitiesWith<NavLinkComponent>()) place({ id, &scene });
		return hash;
	}

	NavInput GatherInput(Scene& scene, std::vector<Entity>* links) { return GatherInputLater(scene, links)(); }

	std::function<NavInput()> GatherInputLater(Scene& scene, std::vector<Entity>* links) {
		NavInput input;
		input.AreaCosts.assign(64, 1.0f);
		input.Min = glm::vec3(1e30f);
		input.Max = glm::vec3(-1e30f);
		for (auto id : scene.GetAllEntitiesWith<NavMeshVolumeComponent>()) {
			Entity e{ id, &scene };
			glm::vec3 a, b;
			BoxOf(scene, e, e.GetComponent<NavMeshVolumeComponent>().Size).Bounds(a, b);
			input.Volumes.emplace_back(a, b);
			input.Min = glm::min(input.Min, a);
			input.Max = glm::max(input.Max, b);
		}
		if (input.Volumes.empty()) { input.Min = input.Max = glm::vec3(0.0f); return [input] { return input; }; }

		Collector collect{ input, input.Min - glm::vec3(2.0f), input.Max + glm::vec3(2.0f) };

		auto placed = CollectGround(scene, collect);

		// Modifiers: one area for each cost
		std::map<float, uint8_t> costAreas;
		for (auto id : scene.GetAllEntitiesWith<NavModifierComponent>()) {
			Entity e{ id, &scene };
			const auto& m = e.GetComponent<NavModifierComponent>();
			NavBox box = BoxOf(scene, e, m.Size);
			if (!m.Walkable) box.Area = Areas::kNone;
			else {
				auto [it, added] = costAreas.emplace(m.Cost, static_cast<uint8_t>(Areas::kFirstCost + costAreas.size()));
				if (it->second >= Areas::kLink) it->second = Areas::kLink - 1;
				box.Area = it->second;
				input.AreaCosts[it->second] = std::max(m.Cost, 0.01f);
			}
			input.Modifiers.push_back(box);
		}

		// Links
		if (links) links->clear();
		for (auto id : scene.GetAllEntitiesWith<NavLinkComponent>()) {
			Entity e{ id, &scene };
			const auto& l = e.GetComponent<NavLinkComponent>();
			const glm::mat4 world = scene.GetWorldTransform(e);
			NavLinkInput link;
			link.A = glm::vec3(world * glm::vec4(l.Start, 1.0f));
			link.B = glm::vec3(world * glm::vec4(l.End, 1.0f));
			link.Radius = std::max(l.Radius, 0.05f);
			link.BothWays = l.BothWays;
			link.ID = static_cast<uint32_t>(input.Links.size() + 1);
			input.Links.push_back(link);
			if (links) links->push_back(e);
		}
		return [input = std::move(input), kept = ReleasedOnMainThread(std::move(placed))] {
			NavInput out = input;
			Collector all{ out, out.Min - glm::vec3(2.0f), out.Max + glm::vec3(2.0f) };
			for (const Placed& p : *kept) all.Mesh(*p.Source, p.World);
			return out;
		};
	}

	std::function<std::vector<glm::vec3>()> GroundLater(Scene& scene, const glm::vec3& min, const glm::vec3& max) {
		NavInput now;
		Collector collect{ now, min, max };
		auto placed = CollectGround(scene, collect);
		// (what cannot reach the box stays out)
		std::erase_if(*placed, [&](const Placed& p) { return !Touches(*p.Source, p.World, min, max); });
		return [now = std::move(now), min, max, kept = ReleasedOnMainThread(std::move(placed))] {
			NavInput all = now;
			Collector rest{ all, min, max };
			for (const Placed& p : *kept) rest.Mesh(*p.Source, p.World);
			std::vector<glm::vec3> corners;
			corners.reserve(all.Triangles.size());
			for (int i : all.Triangles) corners.emplace_back(all.Vertices[i * 3], all.Vertices[i * 3 + 1], all.Vertices[i * 3 + 2]);
			return corners;
		};
	}

	uint64_t GroundSignature(Scene& scene, const glm::vec3& min, const glm::vec3& max) {
		uint64_t hash = 14695981039346656037ull;
		const auto add = [&hash](const auto& value) {
			const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
			for (size_t i = 0; i < sizeof(value); i++) hash = (hash ^ bytes[i]) * 1099511628211ull;
		};
		for (auto id : scene.GetAllEntitiesWith<MeshComponent>()) {
			Entity e{ id, &scene };
			const auto& model = e.GetComponent<MeshComponent>().MeshModel;
			if (!model || model->IsSkinned() || !IsStaticGeometry(e)) continue;
			const glm::mat4 world = scene.GetWorldTransform(e);
			if (!Touches(*model, world, min, max)) continue;
			add(static_cast<uint32_t>(id)); add(world);
			for (const auto& mesh : model->GetMeshes()) { add(mesh->GetUniqueID()); add(mesh->GetVertexVersion()); }
		}
		for (auto id : scene.GetAllEntitiesWith<BoxCollider3DComponent>()) {
			Entity e{ id, &scene };
			if (e.HasComponent<MeshComponent>() || !IsStaticGeometry(e)) continue;
			const auto& box = e.GetComponent<BoxCollider3DComponent>();
			add(static_cast<uint32_t>(id)); add(scene.GetWorldTransform(e)); add(box.Offset); add(box.HalfExtents);
		}
		return hash;
	}

}
