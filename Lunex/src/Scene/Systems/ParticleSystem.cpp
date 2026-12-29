#include "stpch.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "Scene/Systems/LooseGroundSystem.h"
#include "ParticleSystem.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Asset/Prefab.h"
#include "Animation/Skin/VertexGroups.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Physics/Components/RigidBodyComponent.h"
#include "Renderer/Particles/ParticleProgram.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Project/Project.h"
#include "RHI/RHI.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

namespace Lunex {

	using PSC = ParticleSystemComponent;

	// The points of an emitter on a mesh: sampled when the mesh, its groups or the settings change, moved into the
	// emitter's space when one of the two entities moves against the other
	struct SurfaceEmission {
		uint64_t Sampled = 0, Made = 0;
		std::vector<Anim::SurfacePoint> Points;
	};

	namespace {
		constexpr size_t kSurfacePoints = 4096;

		void Mix(uint64_t& hash, const void* data, size_t size) {
			const auto* bytes = static_cast<const uint8_t*>(data);
			for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * 1099511628211ull;
		}
		template<typename T> void Mix(uint64_t& hash, const T& value) { Mix(hash, &value, sizeof(T)); }

		// Emitter shape Surface: the table of births (the one emitters made with nodes use, on the CPU and the GPU)
		void UpdateSurface(Scene* scene, Entity entity, PSC& ps, const glm::mat4& emitter) {
			if (ps.Shape != PSC::EmitterShape::Surface) {
				if (ps.Surface) { ps.Surface.reset(); ps.Program.reset(); }
				return;
			}
			if (!ps.Surface) { ps.Surface = std::make_shared<SurfaceEmission>(); ps.Program.reset(); }
			SurfaceEmission& surface = *ps.Surface;

			Entity of;
			if (ps.SurfaceEntity) of = scene->GetEntityByUUID(ps.SurfaceEntity);
			else of = entity.HasComponent<MeshComponent>() ? entity : scene->GetParent(entity);
			const Ref<Model> model = of && of.HasComponent<MeshComponent>() ? of.GetComponent<MeshComponent>().MeshModel : nullptr;
			if (!model) { surface.Sampled = surface.Made = 0; surface.Points.clear(); ps.Program.reset(); return; }
			const SkinWeightsComponent* groups = of.HasComponent<SkinWeightsComponent>() ? &of.GetComponent<SkinWeightsComponent>() : nullptr;

			uint64_t sampled = 1469598103934665603ull;
			Mix(sampled, model.get());
			for (const auto& mesh : model->GetMeshes()) { Mix(sampled, mesh->GetUniqueID()); Mix(sampled, mesh->GetVertexVersion()); }
			Mix(sampled, groups ? groups->Revision : 0ull);
			Mix(sampled, ps.DensityGroup.data(), ps.DensityGroup.size()); Mix(sampled, '|'); Mix(sampled, ps.SizeGroup.data(), ps.SizeGroup.size());
			Mix(sampled, ps.DensityInvert);
			if (sampled != surface.Sampled) {
				surface.Sampled = sampled;
				const auto meshes = Anim::GroupMeshes(*model);
				const auto counts = Anim::VertexCounts(meshes);
				// (weights made for another mesh are kept but not used: as without a group)
				const bool fits = groups && Anim::Fits(groups->Weights, counts);
				const auto layer = [&](const std::string& name, bool invert) {
					return !name.empty() && fits ? Anim::GroupValues(groups->Weights, counts, name, invert) : Anim::GroupLayer{};
				};
				surface.Points = Anim::SampleSurface(meshes, layer(ps.DensityGroup, ps.DensityInvert), layer(ps.SizeGroup, false), kSurfacePoints, 0x51F2A9u);
			}

			const glm::mat4 toEmitter = glm::inverse(emitter) * scene->GetWorldTransform(of);
			uint64_t made = sampled;
			// (rounded: two entities that move together are not different by the last bits)
			for (int c = 0; c < 4; c++) Mix(made, glm::ivec3(glm::round(glm::vec3(toEmitter[c]) * 10000.0f)));
			Mix(made, ps.StartColor); Mix(made, ps.EndColor); Mix(made, ps.MidColor); Mix(made, ps.MidPoint); Mix(made, ps.Intensity);
			Mix(made, ps.FadeIn); Mix(made, ps.EndSizeScale);
			if (made == surface.Made && ps.Program) return;
			surface.Made = made;
			ps.Program.reset();
			if (surface.Points.empty() || !(std::abs(glm::determinant(glm::mat3(toEmitter))) > 1e-12f)) return;

			auto program = std::make_shared<ParticleProgram>();
			const glm::mat3 normals = glm::transpose(glm::inverse(glm::mat3(toEmitter)));
			program->Births.reserve(surface.Points.size());
			for (const Anim::SurfacePoint& p : surface.Points) {
				ParticleProgram::Birth& birth = program->Births.emplace_back();
				birth.Position = glm::vec3(toEmitter * glm::vec4(p.Position, 1.0f));
				birth.Normal = birth.Velocity = glm::normalize(normals * p.Normal);
				birth.Size = p.Size;
			}
			// (ps.Program is empty here: the colors of the settings)
			for (int i = 0; i < ParticleProgram::kLifeSamples; i++) {
				const float t = static_cast<float>(i) / static_cast<float>(ParticleProgram::kLifeSamples - 1);
				program->Color[i] = ParticleSystem::ColorAt(ps, t);
				program->Size[i] = glm::mix(1.0f, ps.EndSizeScale, t);
			}
			ps.Program = std::move(program);
		}

		float Rand01(uint32_t& state) {
			// xorshift32
			state ^= state << 13; state ^= state >> 17; state ^= state << 5;
			return static_cast<float>(state & 0xFFFFFF) / static_cast<float>(0xFFFFFF);
		}
		float RandRange(uint32_t& state, const glm::vec2& range) { return range.x + (range.y - range.x) * Rand01(state); }

		glm::vec3 RandomUnitVector(uint32_t& s) {
			const float z = Rand01(s) * 2.0f - 1.0f;
			const float a = Rand01(s) * glm::two_pi<float>();
			const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
			return { r * std::cos(a), r * std::sin(a), z };
		}

		// Soft round sprite used when no texture is set
		Ref<Texture2D> DefaultSprite() {
			static Ref<Texture2D>& s_Sprite = *new Ref<Texture2D>([] {
				constexpr uint32_t N = 64;
				std::vector<uint32_t> pixels(N * N);
				for (uint32_t y = 0; y < N; y++)
					for (uint32_t x = 0; x < N; x++) {
						const float dx = (x + 0.5f) / N * 2.0f - 1.0f, dy = (y + 0.5f) / N * 2.0f - 1.0f;
						float a = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
						a = a * a * (3.0f - 2.0f * a);
						pixels[y * N + x] = 0x00FFFFFFu | (static_cast<uint32_t>(a * 255.0f) << 24);
					}
				auto tex = Texture2D::Create(N, N);
				tex->SetData(pixels.data(), N * N * 4);
				return tex;
			}());
			return s_Sprite;
		}

		// (Re)load the assets referenced by the component when their paths change
		void ResolveResources(PSC& ps) {
			if (ps.LoadedTexturePath != ps.TexturePath) {
				ps.LoadedTexturePath = ps.TexturePath;
				ps.RuntimeTexture = ps.TexturePath.empty() ? nullptr : Texture2D::Create(Project::ResolveAssetPath(ps.TexturePath).string());
				if (ps.RuntimeTexture && !ps.RuntimeTexture->IsLoaded()) ps.RuntimeTexture.reset();
			}
			if (ps.LoadedMeshPath != ps.MeshPath) {
				ps.LoadedMeshPath = ps.MeshPath;
				ps.RuntimeMesh.reset();
				if (!ps.MeshPath.empty()) {
					if (auto asset = MeshAsset::LoadShared(Project::ResolveAssetPath(ps.MeshPath))) ps.RuntimeMesh = asset->GetModel();
				}
			}
			if (!ps.RuntimeMesh && ps.Mode == PSC::RenderMode::Mesh) {
				static Ref<Model>& s_Cube = *new Ref<Model>(Model::CreateCube());
				ps.RuntimeMesh = s_Cube;
			}
			if (ps.LoadedMaterialPath != ps.MaterialPath) {
				ps.LoadedMaterialPath = ps.MaterialPath;
				ps.RuntimeMaterial = ps.MaterialPath.empty() ? nullptr : MaterialInstance::Create(Project::ResolveAssetPath(ps.MaterialPath));
			}
			if (ps.LoadedPrefabPath != ps.PrefabPath) {
				ps.LoadedPrefabPath = ps.PrefabPath;
				ps.RuntimePrefab = ps.PrefabPath.empty() ? nullptr : std::static_pointer_cast<void>(Prefab::LoadFromFile(Project::ResolveAssetPath(ps.PrefabPath)));
			}
		}

		float SizeAt(const PSC& ps, const PSC::Particle& p, float t) {
			return p.Size * (ps.Program ? ParticleProgram::Sample(ps.Program->Size, t) : glm::mix(1.0f, ps.EndSizeScale, t));
		}

		// A GPU emitter the CPU has to move (OpenGL): how much of it there is
		float FallbackShare(const PSC& ps) {
			if (ps.Simulation != PSC::SimulationMode::GPU || ps.MaxParticles <= PSC::kMaxFallbackParticles) return 1.0f;
			return static_cast<float>(PSC::kMaxFallbackParticles) / static_cast<float>(ps.MaxParticles);
		}

		// Real entity for Physics / Prefab particles
		uint64_t SpawnEntity(Scene* scene, PSC& ps, const PSC::Particle& p) {
			Entity e;
			if (ps.Mode == PSC::RenderMode::Prefab && ps.RuntimePrefab) {
				auto prefab = std::static_pointer_cast<Prefab>(ps.RuntimePrefab);
				Ref<Scene> sceneRef(scene, [](Scene*) {});   // non-owning
				e = prefab->Instantiate(sceneRef, p.Position);
			}
			else {
				e = scene->CreateEntity("Particle");
				auto& tc = e.GetComponent<TransformComponent>();
				tc.Translation = p.Position;
				tc.Scale = glm::vec3(p.Size);
				auto& mc = e.AddComponent<MeshComponent>();
				mc.MeshModel = ps.RuntimeMesh;
				if (ps.RuntimeMaterial) e.AddOrReplaceComponent<MaterialComponent>().Instance = ps.RuntimeMaterial;
			}
			if (!e) return 0;

			if (ps.Simulation == PSC::SimulationMode::Physics && !e.HasComponent<Rigidbody3DComponent>()) {
				auto& rb = e.AddComponent<Rigidbody3DComponent>();
				rb.Mass = ps.ParticleMass;
				rb.Restitution = ps.Bounce;
				if (!e.HasComponent<SphereCollider3DComponent>() && !e.HasComponent<BoxCollider3DComponent>())
					e.AddComponent<BoxCollider3DComponent>();
			}
			return static_cast<uint64_t>(e.GetUUID());
		}

		void Spawn(Scene* scene, PSC& ps, const glm::mat4& emitter, bool spawnEntities) {
			const int limit = ps.Simulation == PSC::SimulationMode::GPU ? std::min(ps.MaxParticles, PSC::kMaxFallbackParticles) : ps.MaxParticles;
			if (static_cast<int>(ps.Particles.size()) >= limit) return;
			uint32_t& s = ps.RandomState;

			// Position + direction in the emitter's local space
			glm::vec3 local(0.0f), dir(0.0f, 1.0f, 0.0f);
			const ParticleProgram::Birth* birth = nullptr;
			if (ps.Program) {
				// One of the places of its table, turned at random within the spread (as simulate.comp)
				const auto& births = ps.Program->Births;
				birth = &births[std::min(static_cast<size_t>(Rand01(s) * static_cast<float>(births.size())), births.size() - 1)];
				glm::vec3 disc = RandomUnitVector(s);
				disc -= birth->Normal * glm::dot(disc, birth->Normal);
				local = birth->Position + (glm::length(disc) > 1e-4f ? glm::normalize(disc) : glm::vec3(0.0f)) * ps.Program->Jitter * std::sqrt(Rand01(s));
				dir = birth->Velocity;
				const float length = glm::length(dir), angle = glm::radians(ps.ConeAngle);
				if (length > 1e-6f && angle > 0.0f) {
					const glm::vec3 forward = dir / length, side = glm::normalize(glm::cross(forward, std::abs(forward.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
					const float z = glm::mix(1.0f, std::cos(angle), Rand01(s)), around = Rand01(s) * glm::two_pi<float>(), r = std::sqrt(std::max(0.0f, 1.0f - z * z));
					dir = (forward * z + side * (r * std::cos(around)) + glm::cross(forward, side) * (r * std::sin(around))) * length;
				}
			}
			else switch (ps.Shape) {
				case PSC::EmitterShape::Sphere: {
					dir = RandomUnitVector(s);
					local = dir * ps.ShapeRadius * std::cbrt(Rand01(s));
					break;
				}
				case PSC::EmitterShape::Box: {
					local = (glm::vec3(Rand01(s), Rand01(s), Rand01(s)) - 0.5f) * ps.BoxSize;
					break;
				}
				case PSC::EmitterShape::Cone: {
					const float angle = glm::radians(ps.ConeAngle) * std::sqrt(Rand01(s));
					const float az = Rand01(s) * glm::two_pi<float>();
					dir = glm::vec3(std::sin(angle) * std::cos(az), std::cos(angle), std::sin(angle) * std::sin(az));
					const float r = ps.ShapeRadius * std::sqrt(Rand01(s));
					local = glm::vec3(r * std::cos(az), 0.0f, r * std::sin(az));
					break;
				}
				default: {
					dir = RandomUnitVector(s);
					if (dir.y < 0.0f) dir.y = -dir.y;
					break;
				}
			}

			PSC::Particle p;
			const float speed = RandRange(s, ps.Speed);
			if (ps.WorldSpace) {
				p.Position = glm::vec3(emitter * glm::vec4(local, 1.0f));
				const glm::vec3 turned = glm::mat3(emitter) * dir;
				p.Velocity = glm::length(turned) > 1e-8f ? glm::normalize(turned) * glm::length(dir) * speed : glm::vec3(0.0f);
			}
			else {
				p.Position = local;
				p.Velocity = dir * speed;
			}
			p.Life = std::max(0.05f, RandRange(s, ps.Lifetime) * (birth ? birth->Life : 1.0f));
			p.Size = RandRange(s, ps.StartSize) * (birth ? birth->Size : 1.0f);
			if (birth) p.Tint = glm::unpackUnorm4x8(birth->Color);
			p.AngularSpeed = glm::radians(RandRange(s, ps.AngularSpeed));
			p.Rotation = glm::radians(RandRange(s, ps.StartRotation));
			p.Color = ParticleSystem::ColorAt(ps, 0.0f) * p.Tint;
			if (spawnEntities) p.Entity = SpawnEntity(scene, ps, p);
			ps.Particles.push_back(p);
		}

		// The attractors and vortices of the emitter, m/s2 (as simulate.comp)
		glm::vec3 ForcesAt(const PSC& ps, const glm::mat4& emitter, const glm::vec3& at) {
			glm::vec3 sum(0.0f);
			for (const ParticleProgram::Force& f : ps.Program->Forces) {
				const glm::vec3 centre = ps.WorldSpace ? glm::vec3(emitter * glm::vec4(f.Position, 1.0f)) : f.Position;
				const glm::vec3 axis = ps.WorldSpace ? glm::normalize(glm::mat3(emitter) * f.Axis) : f.Axis;
				glm::vec3 to = centre - at;
				if (f.IsVortex > 0.5f) to -= axis * glm::dot(to, axis);
				const float distance = glm::length(to), radius = f.Radius * (ps.WorldSpace ? glm::length(glm::vec3(emitter[0])) : 1.0f);
				const float reach = radius > 0.0f ? glm::clamp(1.0f - distance / radius, 0.0f, 1.0f) : 1.0f;
				const glm::vec3 inward = to / std::max(distance, 0.05f);
				if (f.IsVortex > 0.5f) sum += (glm::cross(inward, axis) * f.Strength + inward * f.Pull + axis * f.Lift) * reach;
				else sum += inward * f.Strength * reach;
			}
			return sum;
		}

		glm::mat4 ParticleTransform(const PSC& ps, const PSC::Particle& p, const glm::mat4& emitter, float size) {
			glm::mat4 m = glm::translate(glm::mat4(1.0f), p.Position) *
				glm::rotate(glm::mat4(1.0f), p.Rotation, glm::vec3(0.3f, 1.0f, 0.2f)) *
				glm::scale(glm::mat4(1.0f), glm::vec3(size));
			return ps.WorldSpace ? m : emitter * m;
		}
	}

	glm::vec4 ParticleSystem::ColorAt(const PSC& ps, float t) {
		if (ps.Program) return ParticleProgram::Sample(ps.Program->Color, t);
		const float m = ps.MidPoint;
		glm::vec4 c = m <= 0.0f ? glm::mix(ps.StartColor, ps.EndColor, t)
			: t < m ? glm::mix(ps.StartColor, ps.MidColor, t / m) : glm::mix(ps.MidColor, ps.EndColor, (t - m) / std::max(1.0f - m, 1e-4f));
		if (ps.FadeIn > 0.0f) c.a *= glm::smoothstep(0.0f, ps.FadeIn, t);
		return glm::vec4(glm::vec3(c) * ps.Intensity, c.a);
	}

	bool ParticleSystemComponent::UsesGpu() const {
		return Simulation == SimulationMode::GPU && (Mode == RenderMode::Billboard || Mode == RenderMode::Mesh) && RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
	}

	// ============================================================================
	// LIFECYCLE
	// ============================================================================

	void ParticleSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto view = m_Context->Registry->view<PSC>();
		for (auto e : view) {
			auto& ps = view.get<PSC>(e);
			ps.Clear();
			ps.PendingEmit = 0;
			ps.EmitAccumulator = 0.0f;
			ps.Play();
			ps.Playing = ps.PlayOnStart;
			ps.RandomState = 0x9E3779B9u ^ static_cast<uint32_t>(e);
		}
	}

	void ParticleSystem::OnRuntimeStop() {
		if (!m_Context || !m_Context->Registry) return;
		auto view = m_Context->Registry->view<PSC>();
		for (auto e : view) view.get<PSC>(e).Clear();
	}

	void ParticleSystem::ForEachEmitter(Scene& scene, const std::function<void(entt::entity, PSC&)>& fn) {
		auto components = scene.GetAllEntitiesWith<PSC>();
		for (auto e : components) fn(e, components.get<PSC>(e));
		auto nodes = scene.GetAllEntitiesWith<GeometryNodesComponent>();
		for (auto e : nodes)
			for (const auto& ps : nodes.get<GeometryNodesComponent>(e).State.Particles.Emitters()) fn(e, *ps);
		for (auto e : scene.GetAllEntitiesWith<LooseGroundComponent>())
			if (PSC* dust = LooseGroundSystem::DustOf(Entity{ e, &scene }.GetComponent<LooseGroundComponent>())) fn(e, *dust);
	}

	// ============================================================================
	// SIMULATION
	// ============================================================================

	// The images, meshes and prefabs of one emitter a step
	PreloadStep ParticleSystem::OnPreload() {
		auto view = m_Context->Registry->view<PSC>();
		for (auto e : view) {
			auto& ps = view.get<PSC>(e);
			if (ps.LoadedTexturePath == ps.TexturePath && ps.LoadedMeshPath == ps.MeshPath && ps.LoadedMaterialPath == ps.MaterialPath && ps.LoadedPrefabPath == ps.PrefabPath) continue;
			ResolveResources(ps);
			return PreloadStep::More;
		}
		return PreloadStep::Done;
	}

	void ParticleSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !m_Context->OwningScene) return;
		Scene* scene = m_Context->OwningScene;
		const bool runtime = mode == SceneMode::Play || mode == SceneMode::Simulate;
		const float dt = std::min(static_cast<float>(ts), 0.1f);

		auto view = m_Context->Registry->view<PSC>();
		for (auto handle : view) {
			auto& ps = view.get<PSC>(handle);
			if (!runtime) {
				// Editor preview: always the cheap simulation, never spawns entities
				if (!ps.PreviewInEditor) { if (ps.Playing) { ps.Clear(); ps.Playing = false; } continue; }
				if (!ps.Playing) ps.Play();
			}
			Update(scene, handle, ps, dt, runtime);
		}
		auto nodes = m_Context->Registry->view<GeometryNodesComponent>();
		for (auto handle : nodes) {
			auto& component = nodes.get<GeometryNodesComponent>(handle);
			ParticleEffect& effect = component.State.Particles;
			effect.Sync(!runtime || component.PlayParticles);
			if (effect.Emitters().empty()) continue;
			// The edited scene shows an effect that ends (an explosion) again and again
			if (!runtime) {
				effect.Idle = effect.IsPlaying() ? 0.0f : effect.Idle + dt;
				if (effect.Idle > effect.LongestLife() + 0.5f) effect.Restart();
			}
			for (const auto& ps : effect.Emitters()) Update(scene, handle, *ps, dt, runtime);
		}
		if (runtime)
			for (auto handle : m_Context->Registry->view<LooseGroundComponent>())
				if (PSC* dust = LooseGroundSystem::DustOf(m_Context->Registry->get<LooseGroundComponent>(handle)); dust && (!dust->Particles.empty() || !dust->PendingAt.empty())) Update(scene, handle, *dust, dt, runtime);
	}

	void ParticleSystem::Update(Scene* scene, entt::entity handle, PSC& ps, float dt, bool runtime) {
		Entity entity{ handle, scene };
		ResolveResources(ps);

		const glm::mat4 emitter = scene->GetWorldTransform(entity);
		const bool spawnEntities = runtime &&
			(ps.Simulation == PSC::SimulationMode::Physics || ps.Mode == PSC::RenderMode::Prefab);

		// ---- Emission ----
		int toEmit = ps.PendingEmit;
		ps.PendingEmit = 0;
		const auto sprays = std::exchange(ps.PendingAt, {});
		if (ps.UsesGpu()) for (const auto& spray : sprays) toEmit += spray.Count;
		if (ps.Playing && ps.CycleTime < 0.0f) ps.CycleTime = std::min(ps.CycleTime + dt, 0.0f);   // waiting to start
		else if (ps.Playing) {
			const float share = ps.UsesGpu() ? 1.0f : FallbackShare(ps);
			if (ps.BurstPending) { toEmit += static_cast<int>(static_cast<float>(ps.Burst) * share); ps.BurstPending = false; }
			ps.EmitAccumulator += ps.Rate * share * dt;
			const int n = static_cast<int>(ps.EmitAccumulator);
			ps.EmitAccumulator -= static_cast<float>(n);
			toEmit += n;
			ps.CycleTime += dt;
			if (ps.CycleTime >= ps.Duration) {
				if (ps.Looping) { ps.CycleTime -= ps.Duration; ps.BurstPending = true; }
				else ps.Playing = false;
			}
		}
		UpdateSurface(scene, entity, ps, emitter);
		if (ps.Shape == PSC::EmitterShape::Surface && !ps.Program) toEmit = 0;   // no mesh, or nothing of it is in the group

		if (ps.UsesGpu()) {
			// The renderer takes the step when it draws the emitter (one that is not drawn does not pile them up)
			static uint64_t s_NextId = 0;
			if (ps.Gpu.Id == 0) ps.Gpu.Id = ++s_NextId;
			if (ps.Gpu.Seconds < 0.1f) ps.Gpu.Born = std::min(ps.Gpu.Born + toEmit, ps.MaxParticles);
			ps.Gpu.Seconds = std::min(ps.Gpu.Seconds + dt, 0.1f);
			ps.Particles.clear();   // (of another simulation)
			return;
		}
		for (int i = 0; i < toEmit; i++) Spawn(scene, ps, emitter, spawnEntities);
		if (ps.Shape != PSC::EmitterShape::Surface || ps.Program) for (const auto& spray : sprays) for (int i = 0; i < spray.Count; i++) {
			const size_t before = ps.Particles.size();
			Spawn(scene, ps, emitter, false);
			if (ps.Particles.size() == before) break;    // (there is no place for more)
			auto& p = ps.Particles.back();
			const glm::vec3 way = RandomUnitVector(ps.RandomState);
			const float out = std::sqrt(Rand01(ps.RandomState));
			const glm::vec3 at = spray.At + glm::vec3(way.x, 0.0f, way.z) * spray.Radius * out;
			const glm::vec3 velocity = spray.Velocity * (0.4f + 0.8f * Rand01(ps.RandomState)) + glm::vec3(way.x, 0.35f * std::abs(way.y), way.z) * (0.3f + 0.35f * glm::length(spray.Velocity));
			if (ps.WorldSpace) { p.Position = at; p.Velocity = velocity; }
			else { const glm::mat4 in = glm::inverse(emitter); p.Position = glm::vec3(in * glm::vec4(at, 1.0f)); p.Velocity = glm::mat3(in) * velocity; }
		}

		// ---- Integrate / age ----
		const glm::vec3 gravity(0.0f, -9.81f * ps.GravityScale, 0.0f);
		const ForceFields fields = scene && !ps.Particles.empty() ? ForceFieldSystem::Gather(*scene, ForceField::Particles) : ForceFields{};
		const glm::mat3 toWorld(emitter), toLocal = fields.Empty() || ps.WorldSpace ? glm::mat3(1.0f) : glm::inverse(toWorld);
		for (auto& p : ps.Particles) {
			p.Age += dt;
			const float t = std::clamp(p.Age / p.Life, 0.0f, 1.0f);
			p.Color = ColorAt(ps, t) * p.Tint;

			if (p.Entity) {
				// Bullet / prefab drives the motion; follow the entity for the visuals
				Entity e = scene->GetEntityByUUID(UUID(p.Entity));
				if (!e) { p.Entity = 0; p.Age = p.Life; continue; }
				auto& tc = e.GetComponent<TransformComponent>();
				p.Position = tc.Translation;
				if (e.HasComponent<Rigidbody3DComponent>()) {
					auto& rb = e.GetComponent<Rigidbody3DComponent>();
					// First frame with a body: give it the emission velocity
					if (rb.RuntimeBody && p.Velocity != glm::vec3(0.0f)) {
						static_cast<RigidBodyComponent*>(rb.RuntimeBody)->SetLinearVelocity(p.Velocity);
						p.Velocity = glm::vec3(0.0f);
					}
				}
				continue;
			}

			glm::vec3 wind(0.0f);
			p.Velocity += gravity * dt;
			if (ps.Program) {
				wind = ps.Program->Wind;
				p.Velocity += (ps.Program->Push + ForcesAt(ps, emitter, p.Position)) * dt;
			}
			p.Velocity = wind + (p.Velocity - wind) * std::max(0.0f, 1.0f - ps.Drag * dt);
			if (!fields.Empty()) {
				const FieldEffect at = fields.At(ps.WorldSpace ? p.Position : glm::vec3(emitter * glm::vec4(p.Position, 1.0f)));
				if (at.Any()) p.Velocity = ps.WorldSpace ? at.Move(p.Velocity, ForceField::kFollow, dt) : toLocal * at.Move(toWorld * p.Velocity, ForceField::kFollow, dt);
			}
			p.Position += p.Velocity * dt;
			p.Rotation += p.AngularSpeed * dt;
			if (ps.CollideWithGround) {
				const float ground = ps.WorldSpace ? ps.GroundHeight : ps.GroundHeight - emitter[3].y;
				if (p.Position.y < ground) {
					p.Position.y = ground;
					if (p.Velocity.y < 0.0f) p.Velocity.y = -p.Velocity.y * ps.Bounce;
					p.Velocity.x *= 0.8f; p.Velocity.z *= 0.8f;
				}
			}
		}

		// ---- Remove dead particles (and their entities) ----
		for (size_t i = 0; i < ps.Particles.size();) {
			auto& p = ps.Particles[i];
			if (p.Age < p.Life) { i++; continue; }
			if (p.Entity) {
				Entity e = scene->GetEntityByUUID(UUID(p.Entity));
				if (e) scene->DestroyEntity(e);
			}
			p = ps.Particles.back();
			ps.Particles.pop_back();
		}
	}

	// ============================================================================
	// RENDERING
	// ============================================================================

	void ParticleSystem::ForEachMeshParticle(Scene* scene,
		const std::function<void(const glm::mat4&, const Ref<Model>&, const Ref<MaterialInstance>&, int)>& fn) {
		auto view = scene->GetAllEntitiesWith<PSC>();
		for (auto handle : view) {
			auto& ps = view.get<PSC>(handle);
			if (ps.Mode != PSC::RenderMode::Mesh || ps.Particles.empty() || !ps.RuntimeMesh || scene->IsHidden(handle)) continue;
			const glm::mat4 emitter = scene->GetWorldTransform(Entity{ handle, scene });
			for (const auto& p : ps.Particles) {
				if (p.Entity) continue;   // drawn by its own entity
				const float t = std::clamp(p.Age / p.Life, 0.0f, 1.0f);
				fn(ParticleTransform(ps, p, emitter, p.Size * glm::mix(1.0f, ps.EndSizeScale, t)), ps.RuntimeMesh, ps.RuntimeMaterial, static_cast<int>(handle));
			}
		}
	}

	void ParticleSystem::SubmitMeshParticles(Scene* scene, entt::registry& registry, bool deferred) {
		static MeshComponent& s_Mesh = *new MeshComponent();   // leaked: no GL teardown after the context
		static MaterialComponent& s_Material = *new MaterialComponent();

		auto view = registry.view<PSC>();
		for (auto handle : view) {
			auto& ps = view.get<PSC>(handle);
			if (ps.Mode != PSC::RenderMode::Mesh || ps.Particles.empty() || !ps.RuntimeMesh) continue;
			const glm::mat4 emitter = scene->GetWorldTransform(Entity{ handle, scene });
			s_Mesh.MeshModel = ps.RuntimeMesh;
			s_Material.Instance = ps.RuntimeMaterial;
			const int id = static_cast<int>(handle);

			for (const auto& p : ps.Particles) {
				if (p.Entity) continue;   // drawn by its own entity
				const float t = std::clamp(p.Age / p.Life, 0.0f, 1.0f);
				const glm::mat4 m = ParticleTransform(ps, p, emitter, p.Size * glm::mix(1.0f, ps.EndSizeScale, t));
				if (deferred) {
					if (s_Material.Instance) DeferredRenderer::SubmitMesh(m, s_Mesh, s_Material, id);
					else DeferredRenderer::SubmitMesh(m, s_Mesh, id);
				}
				else {
					if (s_Material.Instance) Renderer3D::DrawMesh(m, s_Mesh, s_Material, id);
					else Renderer3D::DrawMesh(m, s_Mesh, id);
				}
			}
		}
		s_Mesh.MeshModel.reset();
		s_Material.Instance.reset();
	}

	void ParticleSystem::DrawBillboards(Scene* scene, entt::registry& registry, const glm::vec3& cameraPosition) {
		ForEachEmitter(*scene, [&](entt::entity handle, PSC& ps) {
			// Prefab particles are visible by themselves; in the editor preview they show as sprites
			const bool sprites = ps.Mode == PSC::RenderMode::Billboard ||
				(ps.Mode == PSC::RenderMode::Prefab && !ps.Particles.empty() && ps.Particles.front().Entity == 0);
			if (!sprites || ps.Particles.empty() || scene->IsHidden(handle)) return;

			Ref<Texture2D> texture = ps.RuntimeTexture ? ps.RuntimeTexture : DefaultSprite();
			Renderer2D::SetParticleBlending(ps.AdditiveBlend, false);
			const glm::mat4 emitter = ps.WorldSpace ? glm::mat4(1.0f) : scene->GetWorldTransform(Entity{ handle, scene });
			for (const auto& p : ps.Particles) {
				const float t = std::clamp(p.Age / p.Life, 0.0f, 1.0f);
				const float size = SizeAt(ps, p, t);
				const glm::vec3 pos = ps.WorldSpace ? p.Position : glm::vec3(emitter * glm::vec4(p.Position, 1.0f));

				// Camera-facing quad with roll, tinted by the particle color
				const glm::vec3 toCamera = glm::normalize(cameraPosition - pos);
				glm::vec3 right = glm::cross(glm::vec3(0, 1, 0), toCamera);
				right = glm::length(right) < 1e-4f ? glm::vec3(1, 0, 0) : glm::normalize(right);
				const glm::vec3 up = glm::cross(toCamera, right);
				const float c = std::cos(p.Rotation), s = std::sin(p.Rotation);
				const glm::vec3 r2 = right * c + up * s, u2 = -right * s + up * c;
				glm::mat4 m(1.0f);
				m[0] = glm::vec4(r2 * size, 0.0f);
				m[1] = glm::vec4(u2 * size, 0.0f);
				m[2] = glm::vec4(toCamera, 0.0f);
				m[3] = glm::vec4(pos, 1.0f);
				Renderer2D::DrawQuad(m, texture, 1.0f, p.Color, static_cast<int>(handle));
			}
		});
		Renderer2D::SetParticleBlending(false, true);
	}

} // namespace Lunex
