#pragma once

/**
 * @file ParticleComponents.h
 * @brief Particle emitters.
 */

#include "Core/Core.h"
#include "Core/UUID.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	class Texture2D;
	class Model;
	class MaterialInstance;
	struct ParticleProgram;
	struct SurfaceEmission;

	// ========================================================================
	// PARTICLE SYSTEM
	// ========================================================================

	/**
	 * Emitter of particles. A particle can be a camera-facing sprite, a .lumesh model
	 * (with any material, including node-graph materials) or a .luprefab instance.
	 *
	 * Simulation:
	 *  - Simple:  CPU integration (gravity, drag, ground bounce). Cheap, thousands of particles.
	 *  - Physics: every particle is a real entity with Rigidbody3D + collider simulated by
	 *             Bullet (prefabs keep their own physics components). Use for debris, splashes...
	 *  - GPU:     sprites simulated by the graphics card, hundreds of thousands of them, that collide
	 *             with what the camera sees and take the light of the scene (Vulkan; on OpenGL the
	 *             CPU moves kMaxFallbackParticles at most, without the options marked GPU below).
	 * Scripts/blueprints drive it with Emit / Play / Stop / SetRate.
	 */
	struct ParticleSystemComponent {
		enum class EmitterShape { Point = 0, Sphere, Box, Cone, Surface };
		enum class RenderMode { Billboard = 0, Mesh, Prefab, Volume };
		enum class SimulationMode { Simple = 0, Physics, GPU };
		static constexpr int kMaxGpuParticles = 1 << 20, kMaxGpuModels = 1 << 16, kMaxFallbackParticles = 4000;

		// ---- Emission ----
		bool PlayOnStart = true;
		bool PreviewInEditor = true;     // simulate in Edit mode (Simple + Billboard/Mesh only)
		bool Looping = true;
		float Duration = 5.0f;           // seconds per cycle (when not looping, emission stops after it)
		float Delay = 0.0f;              // seconds from Play to the first particle
		float Rate = 20.0f;              // particles per second
		int Burst = 0;                   // particles emitted at once when the cycle starts
		int MaxParticles = 500;
		bool WorldSpace = true;          // particles stay where they were born when the emitter moves

		// ---- Shape ----
		EmitterShape Shape = EmitterShape::Cone;
		float ShapeRadius = 0.25f;
		glm::vec3 BoxSize{ 1.0f };
		float ConeAngle = 25.0f;         // degrees around the emitter's +Y (Surface: around the normal)
		// Surface: born on the mesh of SurfaceEntity (0 = this entity, or its parent when it has none)
		uint64_t SurfaceEntity = 0;
		std::string DensityGroup;        // vertex group: how many are born where (empty = evenly by area)
		bool DensityInvert = false;
		std::string SizeGroup;           // vertex group: scales the size at birth

		// ---- Particle (min/max ranges) ----
		glm::vec2 Lifetime{ 1.5f, 2.5f };
		glm::vec2 Speed{ 2.0f, 4.0f };
		glm::vec2 StartSize{ 0.15f, 0.3f };
		float EndSizeScale = 0.2f;       // size multiplier at the end of the life
		glm::vec2 StartRotation{ 0.0f, 360.0f };   // degrees they are born turned (0, 0: upright, for sprites with an up side)
		glm::vec2 AngularSpeed{ -90.0f, 90.0f };   // degrees/second
		glm::vec4 StartColor{ 1.0f, 0.9f, 0.6f, 1.0f };
		glm::vec4 EndColor{ 1.0f, 0.3f, 0.1f, 0.0f };

		glm::vec4 MidColor{ 1.0f, 0.6f, 0.2f, 1.0f };
		float MidPoint = 0.0f;           // share of the life at which it has the middle color (0 = no middle color)
		float Intensity = 1.0f;          // multiplies the colors (above 1 it glows)
		float FadeIn = 0.0f;             // share of the life it takes to appear
		float Stretch = 0.0f;            // GPU: seconds of its motion it is drawn along (sparks, rain)

		// ---- Forces ----
		float GravityScale = 0.3f;       // x world gravity (-9.81 Y)
		float Drag = 0.2f;
		bool CollideWithGround = false;
		float GroundHeight = 0.0f;
		float Bounce = 0.4f;

		bool CollideWithScene = false;   // GPU: with the surfaces of the scene (without rays, those the camera sees)
		float CollisionRadius = 0.25f;   // GPU: of the size
		float InheritVelocity = 0.0f;    // GPU: share of the emitter's own motion they are born with
		float Turbulence = 0.0f;         // GPU: acceleration of a flow of swirls
		float TurbulenceSize = 1.0f;     // of a swirl, world units
		float TurbulenceSpeed = 0.3f;    // how fast the flow changes
		float GasPull = 0.0f;            // GPU: how fast they take the speed of the gas domain they are in (per second)

		// ---- Rendering ----
		RenderMode Mode = RenderMode::Billboard;
		SimulationMode Simulation = SimulationMode::Simple;
		std::string TexturePath;         // billboard sprite (empty = soft disc)
		std::string MeshPath;            // .lumesh for Mesh mode
		std::string MaterialPath;        // .lumat for Mesh mode (empty = default material)
		std::string PrefabPath;          // .luprefab for Prefab mode
		bool AdditiveBlend = false;
		bool Lit = false;                // GPU: takes the light and the shadows of the scene (smoke, dust)
		float Softness = 0.3f;           // GPU: distance to a surface at which it starts to fade
		float BreakUp = 0.0f;            // GPU: how much noise eats its edges as it ages (smoke, fire)
		int SheetColumns = 1, SheetRows = 1;   // GPU: frames of the texture, from the top left
		float SheetCycles = 1.0f;        // times they are played over the life
		bool SheetRandomStart = false;
		bool CastShadow = false;         // GPU: they stop the light of the sun (smoke, dust)
		float LightIntensity = 0.0f;     // light they give to the scene, in their color (0 = none)
		int LightCount = 8;              // particles that give it, at most
		float ParticleMass = 0.2f;       // Physics mode
		// Volume mode: every particle is a puff of medium (smoke, steam, fire) of its size;
		// its color is the color of the light it scatters, its alpha scales the density
		float VolumeDensity = 4.0f;      // extinction per unit at the centre of a puff
		float VolumeAnisotropy = 0.3f;
		float VolumeGlow = 0.0f;         // light given off, in the particle's color (fire)
		float VolumeNoise = 0.5f;        // how much noise breaks the puffs up

		// ---- Runtime (not serialized) ----
		struct Particle {
			glm::vec3 Position{ 0.0f };
			glm::vec3 Velocity{ 0.0f };
			float Age = 0.0f;
			float Life = 1.0f;
			float Size = 0.2f;
			float Rotation = 0.0f;
			float AngularSpeed = 0.0f;
			glm::vec4 Color{ 1.0f }, Tint{ 1.0f };   // now; it was born with
			uint64_t Entity = 0;         // spawned entity UUID (Physics / Prefab modes)
		};
		std::vector<Particle> Particles;
		std::shared_ptr<const ParticleProgram> Program;   // of an emitter made with nodes (ParticleEffect), or the points of Surface
		std::shared_ptr<SurfaceEmission> Surface;         // of Surface (ParticleSystem)
		// What the renderer keeps of a GPU emitter, and what waits for its next step
		struct GpuState {
			uint64_t Id = 0;
			uint32_t Epoch = 0, Alive = 0;   // Epoch: goes up to empty it
			float Seconds = 0.0f;
			int Born = 0;
		} Gpu;
		bool Playing = false;
		float CycleTime = 0.0f;
		float EmitAccumulator = 0.0f;
		bool BurstPending = true;
		int PendingEmit = 0;             // Emit(n) requests from scripts/blueprints
		struct Spray { glm::vec3 At, Velocity; float Radius; int Count; };
		std::vector<Spray> PendingAt;    // EmitAt
		uint32_t RandomState = 0x9E3779B9u;
		std::string LoadedMeshPath, LoadedMaterialPath, LoadedTexturePath, LoadedPrefabPath;
		Ref<Model> RuntimeMesh;
		Ref<MaterialInstance> RuntimeMaterial;
		Ref<Texture2D> RuntimeTexture;
		Ref<void> RuntimePrefab;         // Ref<Prefab> (kept opaque to avoid a dependency here)

		void Play() { Playing = true; CycleTime = -std::max(Delay, 0.0f); BurstPending = true; }
		void Stop() { Playing = false; }
		void Emit(int count) { PendingEmit += std::max(count, 0); }
		// Particles in the world round a point, wherever the emitter is. (One on the graphics card emits them at its own place)
		void EmitAt(const glm::vec3& at, const glm::vec3& velocity, float radius, int count) { if (count > 0 && PendingAt.size() < 256) PendingAt.push_back({ at, velocity, radius, count }); }
		void SetRate(float rate) { Rate = std::max(rate, 0.0f); }
		void Clear() { Particles.clear(); Gpu.Epoch++; Gpu.Born = 0; }
		// Its particles live on the graphics card (sprites and models with Simulation = GPU, on Vulkan)
		bool UsesGpu() const;
		size_t CountAlive() const { return UsesGpu() ? Gpu.Alive : Particles.size(); }

		ParticleSystemComponent() = default;
		// (the registry moves components when another one is removed: the live particles go along)
		ParticleSystemComponent(ParticleSystemComponent&&) = default;
		ParticleSystemComponent& operator=(ParticleSystemComponent&&) = default;
		ParticleSystemComponent(const ParticleSystemComponent& other) { *this = other; }
		ParticleSystemComponent& operator=(const ParticleSystemComponent& other) {
			if (this == &other) return *this;
			// Copy settings only: a copy (Play mode scene, duplicate) starts with no live particles
			PlayOnStart = other.PlayOnStart; PreviewInEditor = other.PreviewInEditor; Looping = other.Looping;
			Duration = other.Duration; Delay = other.Delay; Rate = other.Rate; Burst = other.Burst; MaxParticles = other.MaxParticles;
			WorldSpace = other.WorldSpace; Shape = other.Shape; ShapeRadius = other.ShapeRadius; BoxSize = other.BoxSize;
			ConeAngle = other.ConeAngle; SurfaceEntity = other.SurfaceEntity; DensityGroup = other.DensityGroup; DensityInvert = other.DensityInvert;
			SizeGroup = other.SizeGroup; if (Surface) Program.reset(); Surface.reset(); Lifetime = other.Lifetime; Speed = other.Speed; StartSize = other.StartSize;
			EndSizeScale = other.EndSizeScale; StartRotation = other.StartRotation; AngularSpeed = other.AngularSpeed; StartColor = other.StartColor;
			EndColor = other.EndColor; GravityScale = other.GravityScale; Drag = other.Drag;
			CollideWithGround = other.CollideWithGround; GroundHeight = other.GroundHeight; Bounce = other.Bounce;
			Mode = other.Mode; Simulation = other.Simulation; TexturePath = other.TexturePath; MeshPath = other.MeshPath;
			MaterialPath = other.MaterialPath; PrefabPath = other.PrefabPath; AdditiveBlend = other.AdditiveBlend;
			ParticleMass = other.ParticleMass;
			MidColor = other.MidColor; MidPoint = other.MidPoint; Intensity = other.Intensity; FadeIn = other.FadeIn; Stretch = other.Stretch;
			CollideWithScene = other.CollideWithScene; CollisionRadius = other.CollisionRadius; InheritVelocity = other.InheritVelocity;
			Turbulence = other.Turbulence; TurbulenceSize = other.TurbulenceSize; TurbulenceSpeed = other.TurbulenceSpeed; GasPull = other.GasPull;
			Lit = other.Lit; CastShadow = other.CastShadow; LightIntensity = other.LightIntensity; LightCount = other.LightCount; Softness = other.Softness; BreakUp = other.BreakUp;
			SheetColumns = other.SheetColumns; SheetRows = other.SheetRows; SheetCycles = other.SheetCycles; SheetRandomStart = other.SheetRandomStart;
			VolumeDensity = other.VolumeDensity; VolumeAnisotropy = other.VolumeAnisotropy; VolumeGlow = other.VolumeGlow; VolumeNoise = other.VolumeNoise;
			return *this;
		}
	};

	// Serialized fields of ParticleSystemComponent (enums are handled separately)
#define LNX_PARTICLE_FIELDS(F) 	F(PlayOnStart) F(PreviewInEditor) F(Looping) F(Duration) F(Delay) F(Rate) F(Burst) F(MaxParticles) F(WorldSpace) 	F(ShapeRadius) F(BoxSize) F(ConeAngle) F(Lifetime) F(Speed) F(StartSize) F(EndSizeScale) F(StartRotation) F(AngularSpeed) 	F(StartColor) F(EndColor) F(GravityScale) F(Drag) F(CollideWithGround) F(GroundHeight) F(Bounce) 	F(TexturePath) F(MeshPath) F(MaterialPath) F(PrefabPath) F(AdditiveBlend) F(ParticleMass) F(VolumeDensity) F(VolumeAnisotropy) F(VolumeGlow) F(VolumeNoise) \
	F(MidColor) F(MidPoint) F(Intensity) F(FadeIn) F(Stretch) F(CollideWithScene) F(CollisionRadius) F(InheritVelocity) \
	F(Turbulence) F(TurbulenceSize) F(TurbulenceSpeed) F(GasPull) F(Lit) F(CastShadow) F(LightIntensity) F(LightCount) F(Softness) F(BreakUp) F(SheetColumns) F(SheetRows) F(SheetCycles) F(SheetRandomStart) F(SurfaceEntity) F(DensityGroup) F(DensityInvert) F(SizeGroup)

}
