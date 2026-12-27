#include "stpch.h"
#include "GasGatherer.h"

#include "Renderer/Vulkan/SceneRenderer/Gas/GasSimulation.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Renderer/Particles/ParticleProgram.h"
#include "Renderer/Quality.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Camera/CameraData.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// A transform as where it is (meters, no scale nor shear) and how large
		struct Placed {
			glm::mat4 Rigid{ 1.0f };
			glm::vec3 Size{ 0.0f };
		};

		bool Place(const glm::mat4& world, Placed& out) {
			for (int a = 0; a < 3; a++) out.Size[a] = glm::length(glm::vec3(world[a]));
			if (!(glm::determinant(glm::mat3(world)) != 0.0f) || !(std::min(out.Size.x, std::min(out.Size.y, out.Size.z)) > 1e-5f)) return false;
			glm::vec3 x = glm::vec3(world[0]) / out.Size.x, y = glm::vec3(world[1]);
			y = glm::normalize(y - x * glm::dot(x, y));
			out.Rigid = glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(glm::cross(x, y), 0.0f), world[3]);
			return true;
		}

		// Something of the scene that gas cannot go through
		struct Obstacle {
			enum class Kind { Box, Sphere, Cylinder, Mesh };
			Kind Is = Kind::Mesh;
			int Entity = -1;
			std::shared_ptr<const Model> Source;
			glm::mat4 World{ 1.0f };
			glm::mat4 Rigid{ 1.0f };            // of a simple shape
			glm::vec3 Half{ 0.0f };
			glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		};

		std::vector<Obstacle> FindObstacles(Scene& scene) {
			std::vector<Obstacle> out;
			for (auto e : scene.GetAllEntitiesWith<TransformComponent, MeshComponent>()) {
				Entity entity{ e, &scene };
				const MeshComponent& mesh = entity.GetComponent<MeshComponent>();
				// (what burns does not stop its own fire)
				if (!mesh.MeshModel || mesh.MeshModel->GetMeshes().empty() || entity.HasComponent<GasSourceComponent>() || mesh.Pieces || scene.IsHidden(e)) continue;
				if (entity.HasComponent<ShapeKeysComponent>()) continue;   // (its vertices can change while a worker reads them)
				Obstacle o;
				o.Entity = static_cast<int>(e);
				o.World = scene.GetWorldTransform(entity);
				glm::vec3 localMin(1e30f), localMax(-1e30f);
				bool skinned = false;
				for (const auto& part : mesh.MeshModel->GetMeshes()) {
					localMin = glm::min(localMin, part->GetAABBMin());
					localMax = glm::max(localMax, part->GetAABBMax());
					skinned = skinned || part->IsSkinned();
				}
				Mesh::TransformAABB(o.World, localMin, localMax, o.Min, o.Max);
				Placed placed;
				const bool simple = !mesh.Generated && mesh.Type != ModelType::FromFile && !entity.HasComponent<TerrainComponent>();
				if ((simple || skinned) && Place(o.World, placed)) {
					o.Rigid = placed.Rigid;
					o.Half = (localMax - localMin) * 0.5f * placed.Size;
					o.Rigid[3] = o.World * glm::vec4((localMin + localMax) * 0.5f, 1.0f);
					if (skinned) {
						// (a character: a column as wide as its body is thick; the arms of its first pose do not count)
						o.Is = Obstacle::Kind::Cylinder;
						o.Half.x = o.Half.z = std::min(o.Half.x, o.Half.z);
					}
					else o.Is = mesh.Type == ModelType::Sphere ? Obstacle::Kind::Sphere : mesh.Type == ModelType::Cylinder ? Obstacle::Kind::Cylinder : Obstacle::Kind::Box;
				}
				else {
					o.Source = mesh.MeshModel;
					if (Place(o.World, placed)) {
						o.Rigid = placed.Rigid;
						o.Half = (localMax - localMin) * 0.5f * placed.Size;
						o.Rigid[3] = o.World * glm::vec4((localMin + localMax) * 0.5f, 1.0f);
					}
				}
				out.push_back(std::move(o));
			}
			return out;
		}

		uint64_t Mix(uint64_t h, const void* data, size_t size) {
			const auto* bytes = static_cast<const uint8_t*>(data);
			for (size_t i = 0; i < size; i++) h = (h ^ bytes[i]) * 1099511628211ull;
			return h;
		}

		struct Box { glm::vec3 Min{ 0.0f }, Max{ 0.0f }; };
		bool Touch(const Box& a, const glm::vec3& mn, const glm::vec3& mx) { return glm::all(glm::lessThan(a.Min, mx)) && glm::all(glm::greaterThan(a.Max, mn)); }

		// What each particle of an emitter leaves in the domain
		struct ParticleFeed { float Fuel, Temperature, Smoke, Flow, Radius, InheritVelocity; };
		void AddParticles(entt::entity e, const glm::mat4& world, const ParticleSystemComponent& ps, const ParticleFeed& feed, const Box& box, GasDomain& out) {
			// (its particles can come in from outside: as far as the box is large)
			const glm::vec3 around = box.Max - box.Min;
			if (out.Sources.size() >= kMaxGasSources || !ps.UsesGpu() || ps.Gpu.Id == 0 || ps.Gpu.Alive == 0) return;
			if (!Touch({ box.Min - around, box.Max + around }, glm::vec3(world[3]), glm::vec3(world[3]))) return;
			GPUGasSource& g = out.Data.Sources[out.Sources.size()];
			g.ToShape = ps.WorldSpace ? out.Data.ToGrid : out.Data.ToGrid * world;
			g.Shape = glm::vec4(std::clamp(feed.Radius / out.Grid.CellSize, 1.2f, 4.0f), 0.0f, 0.0f, static_cast<float>(GPUGasSource::Particles));
			g.Feed = glm::max(glm::vec4(feed.Temperature, feed.Fuel, feed.Smoke, feed.Flow), 0.0f);
			g.Velocity = glm::vec4(std::max(feed.InheritVelocity, 0.0f), 0.0f, 0.0f, 0.0f);
			out.Sources.push_back({ static_cast<int>(e), glm::mat4(1.0f) });
			out.Inherit.push_back(0.0f);
			out.Emitters.push_back(ps.Gpu.Id);
		}

		void AddSources(Scene& scene, const Box& box, GasDomain& out) {
			// The particles of a node graph that feed it (Particles Feed Gas)
			for (auto e : scene.GetAllEntitiesWith<TransformComponent, GeometryNodesComponent>()) {
				Entity entity{ e, &scene };
				const auto& emitters = entity.GetComponent<GeometryNodesComponent>().State.Particles.Emitters();
				if (emitters.empty() || scene.IsHidden(e)) continue;
				for (const auto& ps : emitters) {
					if (!ps->Program || ps->Program->Gas.Flow <= 0.0f) continue;
					const auto& gas = ps->Program->Gas;
					AddParticles(e, scene.GetWorldTransform(entity), *ps, { gas.Fuel, gas.Temperature, gas.Smoke, gas.Flow, gas.Radius, gas.InheritVelocity }, box, out);
				}
			}
			for (auto e : scene.GetAllEntitiesWith<TransformComponent, GasSourceComponent>()) {
				if (out.Sources.size() >= kMaxGasSources) break;
				Entity entity{ e, &scene };
				const GasSourceComponent& s = entity.GetComponent<GasSourceComponent>();
				if (!s.IsFeeding() || scene.IsHidden(e)) continue;
				const glm::mat4 world = scene.GetWorldTransform(entity);
				if (s.Shape == GasSourceComponent::SourceShape::Particles) {
					const ParticleFeed feed{ s.Fuel, s.Temperature, s.Smoke, s.Flow, s.ParticleRadius, s.InheritVelocity };
					if (entity.HasComponent<ParticleSystemComponent>()) AddParticles(e, world, entity.GetComponent<ParticleSystemComponent>(), feed, box, out);
					if (entity.HasComponent<GeometryNodesComponent>())
						for (const auto& ps : entity.GetComponent<GeometryNodesComponent>().State.Particles.Emitters())
							if (!ps->Program || ps->Program->Gas.Flow <= 0.0f) AddParticles(e, world, *ps, feed, box, out);
					continue;
				}
				Placed placed;
				if (!Place(world, placed)) continue;
				glm::vec3 mn, mx;
				Mesh::TransformAABB(world, glm::vec3(-0.5f), glm::vec3(0.5f), mn, mx);
				if (!Touch(box, mn, mx)) continue;
				GPUGasSource& g = out.Data.Sources[out.Sources.size()];
				g.ToShape = glm::inverse(placed.Rigid) * out.Data.ToWorld;
				g.Shape = glm::vec4(placed.Size * 0.5f, static_cast<float>(s.Shape));
				g.Feed = glm::vec4(std::max(s.Temperature, 0.0f), std::max(s.Fuel, 0.0f), std::max(s.Smoke, 0.0f), std::max(s.Flow, 0.0f));
				const glm::mat3 toGrid = glm::transpose(glm::mat3(out.Data.ToWorld) / out.Grid.CellSize);
				g.Velocity = glm::vec4(toGrid * (glm::mat3(placed.Rigid) * s.Velocity), s.Burst);
				const float thin = std::min(placed.Size.x, std::min(placed.Size.y, placed.Size.z)) * 0.5f;
				g.Noise = glm::vec4(std::clamp(s.BreakUp, 0.0f, 1.0f) * (s.Shape == GasSourceComponent::SourceShape::Disc ? std::min(placed.Size.x, placed.Size.z) * 0.5f : thin),
					1.0f / std::max(s.BreakUpSize, 1e-3f), static_cast<float>(static_cast<uint32_t>(e) % 97) * 3.7f, 0.0f);
				out.Sources.push_back({ static_cast<int>(e), placed.Rigid });
				out.Inherit.push_back(s.InheritVelocity);
				out.Emitters.push_back(0);
			}
			out.Data.Counts.x = static_cast<int>(out.Sources.size());
		}

		void AddSolids(const std::vector<Obstacle>& obstacles, const Box& box, GasDomain& out) {
			uint64_t key = 14695981039346656037ull;
			const auto add = [&out](const Obstacle& o, GPUGasSolid::Kind kind) {
				GPUGasSolid& g = out.Data.Solids[out.Solids.size()];
				g.ToShape = glm::inverse(o.Rigid) * out.Data.ToWorld;
				g.Shape = glm::vec4(o.Half, static_cast<float>(kind));
				g.Middle = out.Data.ToGrid * o.Rigid[3];
				out.Solids.push_back({ o.Entity, o.Rigid });
			};
			std::vector<const Obstacle*> meshes;
			for (const Obstacle& o : obstacles) {
				if (!Touch(box, o.Min, o.Max)) continue;
				// (smaller than a cell: it would come and go between them)
				const glm::vec3 size = o.Max - o.Min;
				if (std::max(size.x, std::max(size.y, size.z)) < out.Grid.CellSize) continue;
				if (o.Is != Obstacle::Kind::Mesh) {
					if (out.Solids.size() >= kMaxGasSolids) continue;
					add(o, o.Is == Obstacle::Kind::Sphere ? GPUGasSolid::Sphere : o.Is == Obstacle::Kind::Cylinder ? GPUGasSolid::Cylinder : GPUGasSolid::Box);
					continue;
				}
				GasSolidMesh mesh{ o.Source.get(), out.Data.ToGrid * o.World };
				for (const auto& part : o.Source->GetMeshes()) {
					const uint64_t which[2] = { part->GetUniqueID(), part->GetVertexVersion() };
					key = Mix(key, which, sizeof(which));
				}
				// (a tenth of a cell is not another place)
				glm::mat4 rounded = mesh.ToCells * 10.0f;
				for (int column = 0; column < 4; column++) rounded[column] = glm::round(rounded[column]) + 0.0f;
				key = Mix(key, &rounded, sizeof(rounded));
				out.Meshes.push_back(mesh);
				if (o.Half != glm::vec3(0.0f)) meshes.push_back(&o);
				out.KeepAlive.push_back(o.Source);
			}
			out.MeshKey = out.Meshes.empty() ? 0 : std::max<uint64_t>(key, 1);
			// (their speed, in the room that is left; the simulation takes out the ones that stand still)
			for (const Obstacle* o : meshes) if (out.Solids.size() < kMaxGasSolids) add(*o, GPUGasSolid::Motion);
			out.Data.Counts.y = static_cast<int>(out.Solids.size());
		}

		GPUGasDomain Describe(const GasDomainComponent& c, const GasGrid& grid, const glm::mat3& axes) {
			GPUGasDomain d;
			const glm::mat3 toGrid = glm::transpose(axes);
			d.Size = glm::ivec4(grid.Cells, grid.BrickCount());
			d.Burn = glm::vec4(std::max(c.Ignition, 0.0f), std::max(c.BurnRate, 0.0f), c.Heat, std::max(c.Soot, 0.0f));
			d.Grow = glm::vec4(c.Expansion, std::max(c.Cooling, 0.0f), std::max(c.SmokeFade, 0.0f), std::max(c.AirDrag, 0.0f));
			d.Up = glm::vec4(toGrid * glm::vec3(0.0f, 1.0f, 0.0f), c.Lift);
			d.Wind = glm::vec4(toGrid * c.Wind, c.SmokeWeight);
			d.Eddies = glm::vec4(std::max(c.Swirl, 0.0f), std::max(c.Turbulence, 0.0f), 1.0f / std::max(c.TurbulenceSize, 0.02f), 0.8f);
			const int open = (c.OpenSides ? 1 | 2 | 16 | 32 : 0) | (c.OpenBottom ? 4 : 0) | (c.OpenTop ? 8 : 0);
			d.Counts = glm::ivec4(0, 0, open, 0);
			d.Smoke = glm::vec4(glm::clamp(c.SmokeColor, glm::vec3(0.0f), glm::vec3(1.0f)), std::max(c.SmokeDensity, 0.0f));
			d.Fire = glm::vec4(glm::max(c.FireTint, glm::vec3(0.0f)), std::max(c.FireIntensity, 0.0f));
			d.Look = glm::vec4(std::clamp(c.FlameTemperature, 500.0f, 12000.0f), std::clamp(c.Anisotropy, -0.9f, 0.9f), 1.0f, 256.0f);
			d.Sun = glm::vec4(0.0f, 1.0f, 0.0f, -1.0f);
			return d;
		}
	}

	void GatherGas(Scene& scene, const VulkanRenderView& view, const ViewFrustum& frustum, const GasSimulation& gas, SceneFrameData& data) {
		if (view.ViewID >= kPreviewFirstView) return;
		struct Found { GasDomain Domain; entt::entity Entity; Box Bounds; bool Awake; };
		std::vector<Found> found;
		for (auto e : scene.GetAllEntitiesWith<TransformComponent, GasDomainComponent>()) {
			Entity entity{ e, &scene };
			GasDomainComponent& c = entity.GetComponent<GasDomainComponent>();
			Placed where;
			if (c.State.Id == 0 || scene.IsHidden(e) || !Place(scene.GetWorldTransform(entity), where)) continue;
			c.State.Voxels = gas.GetVoxels(c.State.Id);
			Found f{ {}, e, {}, gas.IsAwake(c.State.Id) };
			GasDomain& out = f.Domain;
			out.Id = c.State.Id;
			out.Epoch = c.State.Epoch;
			out.CastsShadow = c.CastShadow;
			out.Time = c.State.Time;
			out.Distance = glm::distance(view.CameraPosition, glm::vec3(where.Rigid[3]));
			out.Grid = GasGrid::Fit(where.Size, Quality::Scaled(c.Resolution, Quality::Get().GasResolution));
			out.Data = Describe(c, out.Grid, glm::mat3(where.Rigid));
			// (whole cells: what is over the size of the entity goes to its sides and its top)
			const glm::vec3 size = glm::vec3(out.Grid.Cells) * out.Grid.CellSize;
			const glm::vec3 corner(-0.5f * size.x, -0.5f * where.Size.y, -0.5f * size.z);
			out.Data.ToWorld = where.Rigid * glm::translate(glm::mat4(1.0f), corner) * glm::scale(glm::mat4(1.0f), glm::vec3(out.Grid.CellSize));
			out.Data.ToGrid = glm::inverse(out.Data.ToWorld);
			Mesh::TransformAABB(out.Data.ToWorld, glm::vec3(0.0f), glm::vec3(out.Grid.Cells), f.Bounds.Min, f.Bounds.Max);
			out.Size = std::abs(view.Projection[1][1]) * 0.5f * glm::length(f.Bounds.Max - f.Bounds.Min) /
				(view.Projection[3][3] != 0.0f ? 1.0f : std::max(glm::distance(view.CameraPosition, (f.Bounds.Min + f.Bounds.Max) * 0.5f), 1e-3f));
			AddSources(scene, f.Bounds, out);
			out.Data.Own.y = 0;
			for (const ForceField& field : data.Fields.Near(ForceField::Gas, f.Bounds.Min, f.Bounds.Max).Items)
				if (out.Data.Own.y < kMaxGasFields) out.Data.Fields[out.Data.Own.y++] = field.Data;
			// (one with no gas and nothing to feed it takes neither time nor memory)
			if (f.Awake || out.Data.Counts.x > 0) found.push_back(std::move(f));
		}
		if (found.empty()) return;
		std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.Domain.Distance < b.Domain.Distance; });
		if (found.size() > kMaxGasDomains) found.resize(kMaxGasDomains);
		int sun = data.SunIndex;
		for (size_t i = 0; sun < 0 && i < data.Lights.size(); i++) if (static_cast<int>(data.Lights[i].DirType.w) == 0) sun = static_cast<int>(i);
		std::vector<Obstacle> obstacles;
		bool looked = false;
		for (auto f = found.rbegin(); f != found.rend(); ++f) {   // the farthest first
			GasDomain& out = data.Gas.emplace_back(std::move(f->Domain));
			out.Visible = frustum.IntersectsAABB(f->Bounds.Min, f->Bounds.Max);
			// (its axes are as long as a cell)
			if (sun >= 0) out.Data.Sun = glm::vec4(glm::transpose(glm::mat3(out.Data.ToWorld) / out.Grid.CellSize) * -glm::normalize(glm::vec3(data.Lights[sun].DirType)), static_cast<float>(sun));
			if (const auto own = data.GasLightOf.find(out.Id); own != data.GasLightOf.end()) out.Data.Own.x = own->second;
			// The particles it carries (the nearest domain, the last one here, wins)
			for (ParticleEmitter& emitter : data.Emitters) {
				const glm::vec3 at(emitter.Data.World[3]);
				if (emitter.Data.GasPull.x <= 0.0f || !Touch(f->Bounds, at, at)) continue;
				emitter.Gas = out.Id;
				emitter.Data.ToGas = out.Data.ToGrid;
				emitter.Data.Gas = glm::vec4(glm::vec3(out.Grid.Cells), out.Grid.CellSize);
			}
			if (!Entity{ f->Entity, &scene }.GetComponent<GasDomainComponent>().Collide) continue;
			if (!looked) { obstacles = FindObstacles(scene); looked = true; }
			AddSolids(obstacles, f->Bounds, out);
		}
	}

	void GatherGasLights(Scene& scene, const VulkanRenderView& view, const GasSimulation& gas, SceneFrameData& data) {
		if (view.ViewID >= kPreviewFirstView) return;
		for (auto e : scene.GetAllEntitiesWith<TransformComponent, GasDomainComponent>()) {
			const GasDomainComponent& c = Entity{ e, &scene }.GetComponent<GasDomainComponent>();
			const GasGlow* glow = c.LightIntensity > 0.0f && !scene.IsHidden(e) ? gas.GetGlow(c.State.Id) : nullptr;
			if (!glow) continue;
			// (the smoke keeps part of what the fire gives off)
			const glm::vec3 color = glow->Color * c.LightIntensity * 0.6f;
			const float power = std::max(color.r, std::max(color.g, color.b));
			if (!(power > 1e-3f)) continue;
			const float range = std::clamp(std::sqrt(power / 0.02f), 1.0f, 60.0f);
			GPULight l;
			// (a little over its middle: what burns on the ground does not burn a hole of light in it)
			l.PosRange = glm::vec4(glow->Position + glm::vec3(0.0f, 0.4f * glow->Radius, 0.0f), range);
			l.DirType = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f);
			l.Color = glm::vec4(color / power, power * std::max(range * range * 0.01f, 1.0f));
			l.Cone = glm::vec4(1.0f, 0.0f, -1.0f, c.LightShadows ? 0.0f : 1.0f);
			const int index = static_cast<int>(data.Lights.size());
			if (c.LightShadows && view.Shadows) data.LocalCandidates.push_back({ index, glm::distance(glm::vec3(l.PosRange), view.CameraPosition), 0.0f, static_cast<int>(e) });
			data.GasLightOf[c.State.Id] = index;
			data.Lights.push_back(l);
		}
	}

}
