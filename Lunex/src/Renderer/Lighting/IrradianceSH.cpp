#include "stpch.h"
#include "IrradianceSH.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kPi = 3.14159265358979f;
		// Cosine lobe convolution per band (A0 = PI, A1 = 2PI/3, A2 = PI/4), divided by PI
		constexpr float kBand[9] = { 1.0f, 2.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f };
	}

	std::array<float, 9> IrradianceSH::Basis(const glm::vec3& n) {
		return {
			0.282095f,
			0.488603f * n.y, 0.488603f * n.z, 0.488603f * n.x,
			1.092548f * n.x * n.y, 1.092548f * n.y * n.z, 0.315392f * (3.0f * n.z * n.z - 1.0f),
			1.092548f * n.x * n.z, 0.546274f * (n.x * n.x - n.y * n.y),
		};
	}

	glm::vec3 IrradianceSH::Evaluate(const glm::vec3& n) const {
		const auto y = Basis(n);
		glm::vec3 sum(0.0f);
		for (int i = 0; i < 9; i++) sum += Coefficients[i] * y[i];
		return glm::max(sum, glm::vec3(0.0f));
	}

	IrradianceSH IrradianceSH::FromEquirect(uint32_t width, uint32_t height, const std::function<glm::vec3(uint32_t, uint32_t)>& texel, uint32_t maxSamples) {
		IrradianceSH sh;
		if (width == 0 || height == 0) return sh;
		const uint32_t sw = std::min(width, maxSamples), sh_ = std::min(height, std::max(1u, maxSamples / 2));
		std::array<glm::vec3, 9> sum{};
		float weight = 0.0f;
		for (uint32_t j = 0; j < sh_; j++) {
			const float v = (static_cast<float>(j) + 0.5f) / static_cast<float>(sh_);
			const float theta = v * kPi;
			const float sinTheta = std::sin(theta);
			const uint32_t y = std::min(height - 1, static_cast<uint32_t>(v * static_cast<float>(height)));
			for (uint32_t i = 0; i < sw; i++) {
				const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(sw);
				const float phi = (u - 0.5f) * 2.0f * kPi;
				const glm::vec3 d(sinTheta * std::cos(phi), std::cos(theta), sinTheta * std::sin(phi));
				const uint32_t x = std::min(width - 1, static_cast<uint32_t>(u * static_cast<float>(width)));
				glm::vec3 radiance = texel(x, y);
				if (!std::isfinite(radiance.x + radiance.y + radiance.z)) continue;
				const auto basis = Basis(d);
				for (int k = 0; k < 9; k++) sum[k] += radiance * basis[k] * sinTheta;
				weight += sinTheta;
			}
		}
		if (weight <= 0.0f) return sh;
		// Integral over the sphere: each sample covers 4PI * sinTheta / sum(sinTheta)
		const float scale = 4.0f * kPi / weight;
		for (int k = 0; k < 9; k++) sh.Coefficients[k] = sum[k] * scale * kBand[k];
		return sh;
	}

}
