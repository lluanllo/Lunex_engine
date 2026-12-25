#include "stpch.h"
#include "ParticleEmitter.h"

#include "GeoMath.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Geo {

	namespace {
		float MeanScale(const glm::mat4& m) { return std::cbrt(std::abs(glm::determinant(glm::mat3(m)))); }

		ParticleBirth Moved(ParticleBirth b, const glm::mat4& m, const glm::mat3& normals, float scale) {
			b.Position = glm::vec3(m * glm::vec4(b.Position, 1.0f));
			b.Velocity = glm::mat3(m) * b.Velocity;
			const glm::vec3 n = normals * b.Normal;
			const float length = glm::length(n);
			if (length > 1e-8f) b.Normal = n / length;
			b.Size *= scale;
			return b;
		}
		glm::mat3 NormalMatrix(const glm::mat4& m) {
			return std::abs(glm::determinant(glm::mat3(m))) > 1e-12f ? glm::transpose(glm::inverse(glm::mat3(m))) : glm::mat3(1.0f);
		}

		void MoveForces(std::vector<ParticleForce>& forces, const glm::mat4& m, float scale) {
			for (ParticleForce& f : forces) {
				f.Position = glm::vec3(m * glm::vec4(f.Position, 1.0f));
				const glm::vec3 axis = glm::mat3(m) * f.Axis;
				if (glm::length(axis) > 1e-8f) f.Axis = glm::normalize(axis);
				f.Radius *= scale;
			}
		}
	}

	void ParticleEmitter::Transform(const glm::mat4& m) {
		const float scale = MeanScale(m);
		if (Births) {
			const glm::mat3 normals = NormalMatrix(m);
			auto moved = std::make_shared<std::vector<ParticleBirth>>(*Births);
			for (ParticleBirth& b : *moved) b = Moved(b, m, normals, scale);
			Births = std::move(moved);
		}
		Jitter *= scale;
		MoveForces(Forces, m, scale);
	}

	void ParticleEmitter::Repeat(const std::vector<glm::mat4>& places) {
		if (places.empty() || !Births || Births->empty()) return;
		if (places.size() == 1) { Transform(places[0]); return; }
		// Births of each place: all of them, or some spread over the list when they would be too many
		const size_t each = std::clamp(kMaxBirths / places.size(), size_t(1), Births->size());
		const size_t shown = std::min(places.size(), kMaxBirths);
		auto all = std::make_shared<std::vector<ParticleBirth>>();
		all->reserve(each * shown);
		for (size_t p = 0; p < shown; p++) {
			const glm::mat4& m = places[p * places.size() / shown];
			const glm::mat3 normals = NormalMatrix(m);
			const float scale = MeanScale(m);
			for (size_t i = 0; i < each; i++) {
				const size_t source = (i * Births->size() / each + p) % Births->size();   // (+ p: not the same ones in every place)
				all->push_back(Moved((*Births)[source], m, normals, scale));
			}
		}
		Births = std::move(all);
		const float scale = MeanScale(places[0]), count = static_cast<float>(places.size());
		Jitter *= scale;
		MoveForces(Forces, places[0], scale);
		constexpr float kMost = 1 << 20;
		Rate *= count;
		Burst = static_cast<int>(std::min(static_cast<float>(Burst) * count, kMost));
		MaxParticles = static_cast<int>(std::min(static_cast<float>(MaxParticles) * count, kMost));
	}

}
