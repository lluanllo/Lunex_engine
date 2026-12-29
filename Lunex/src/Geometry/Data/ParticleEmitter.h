#pragma once

/**
 * @file ParticleEmitter.h
 * @brief A particle emitter as a piece of geometry: the Particle Emitter node makes one from a mesh, curves or points,
 * the force and look nodes change those that pass through them, and Join Geometry puts several in the same effect.
 * Only data: the entity's GeometryNodesComponent runs them (ParticleSystem).
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Geo {

	// Somewhere particles are born, and what its fields gave there
	struct ParticleBirth {
		glm::vec3 Position{ 0.0f };
		glm::vec3 Normal{ 0.0f, 1.0f, 0.0f };   // the disc of radius Jitter they are spread over
		glm::vec3 Velocity{ 0.0f };
		float Life = 2.0f;
		float Size = 0.1f;
		glm::vec4 Color{ 1.0f };
	};

	struct ParticleForce {
		enum class Kind : uint8_t { Attractor, Vortex };
		Kind Type = Kind::Attractor;
		glm::vec3 Position{ 0.0f };
		glm::vec3 Axis{ 0.0f, 1.0f, 0.0f };
		float Radius = 0.0f;                 // reaches this far, fading out (0 = everywhere)
		float Strength = 0.0f;               // attractor: towards it; vortex: round the axis (m/s2)
		float Pull = 0.0f, Lift = 0.0f;      // vortex: towards the axis, along it
	};

	struct ParticleEmitter {
		static constexpr int kLifeSamples = 64, kMaxForces = 8, kMaxTrailPoints = 32;
		static constexpr size_t kMaxBirths = 16384;

		uint64_t Key = 0;                    // the node that made it: its particles go on when the graph runs again

		// ---- Emission ----
		float Rate = 50.0f;                  // per second
		int Burst = 0;                       // at the start of each cycle
		int MaxParticles = 2000;
		bool Loop = true;
		float Duration = 5.0f, Delay = 0.0f; // seconds
		bool WorldSpace = true;
		float InheritVelocity = 0.0f;

		// ---- Birth ----
		std::shared_ptr<const std::vector<ParticleBirth>> Births;
		float Jitter = 0.0f;
		float LifeRandom = 0.0f, SpeedRandom = 0.0f, SizeRandom = 0.0f;   // share of the value taken away at most
		float Spread = 0.0f;                 // degrees around the velocity
		glm::vec2 Rotation{ 0.0f }, Spin{ 0.0f };   // degrees, degrees per second: from, to

		// ---- Motion ----
		float Gravity = 0.0f, Drag = 0.0f;   // x world gravity, per second
		glm::vec3 Wind{ 0.0f };              // speed of the air that Drag takes them to
		glm::vec3 Force{ 0.0f };             // m/s2
		float Turbulence = 0.0f, TurbulenceSize = 1.0f, TurbulenceSpeed = 0.3f;
		std::vector<ParticleForce> Forces;
		bool CollideScene = false, CollideGround = false;
		float GroundHeight = 0.0f, Bounce = 0.4f, CollisionRadius = 0.25f;

		// ---- Look ----
		enum class Look : uint8_t { Unlit, Lit, Additive };
		Look Shading = Look::Unlit;
		std::array<glm::vec4, kLifeSamples> ColorOverLife = Filled<glm::vec4>(glm::vec4(1.0f));   // x the color of the birth
		std::array<float, kLifeSamples> SizeOverLife = Filled<float>(1.0f);                       // x the size of the birth
		std::string Image;                   // empty = soft disc
		int Columns = 1, Rows = 1;
		float Cycles = 1.0f;
		bool RandomStart = false;
		bool CastShadow = false;
		float LightIntensity = 0.0f;         // light they give to the scene (0 = none)
		int LightCount = 8;
		float Intensity = 1.0f, Softness = 0.3f, BreakUp = 0.0f, Stretch = 0.0f;

		// ---- Gas ----
		struct GasFeed {                     // what each particle leaves in the Gas Domain it crosses
			float Fuel = 0.0f, Temperature = 0.0f, Smoke = 0.0f;
			float Flow = 0.0f;               // how fast (per second); 0 = nothing
			float Radius = 0.1f, InheritVelocity = 1.0f;
		} Gas;

		// ---- Trail ----
		float TrailLength = 0.0f;            // seconds of the path it leaves (0 = none)
		float TrailWidth = 0.5f, TrailEnd = 0.0f;   // x its size, at the particle and at the end
		int TrailPoints = 12;
		bool ShowSprite = true;

		template<typename T>
		static std::array<T, kLifeSamples> Filled(const T& v) { std::array<T, kLifeSamples> a; a.fill(v); return a; }

		// `m`: scales the births, their velocities, the places of the forces and the sizes
		void Transform(const glm::mat4& m);
		// The same emitter in each of `places`: their births shared out, as many particles as all of them
		void Repeat(const std::vector<glm::mat4>& places);
	};

}
