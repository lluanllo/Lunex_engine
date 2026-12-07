#pragma once

/**
 * @file IrradianceSH.h
 * @brief The diffuse light of an environment as 9 spherical harmonics (Ramamoorthi & Hanrahan):
 * what a matte surface facing any direction receives, without sampling the sky per pixel.
 * Shared by the raster renderers (Vulkan and OpenGL); the shaders evaluate it with
 * `EnvIrradiance` (same basis and order as Basis below).
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>

namespace Lunex {

	struct IrradianceSH {
		// Coefficients already convolved with the cosine lobe and divided by PI: the shader's sum is
		// the radiance a white Lambert surface reflects (multiply by the albedo)
		std::array<glm::vec3, 9> Coefficients{};

		// An equirectangular map (row 0 = straight up, u = atan(z, x) / 2PI + 0.5), read through
		// `texel`; at most `maxSamples` texels a side are used
		static IrradianceSH FromEquirect(uint32_t width, uint32_t height, const std::function<glm::vec3(uint32_t x, uint32_t y)>& texel,
			uint32_t maxSamples = 256);

		// Real SH basis in the order the coefficients use
		static std::array<float, 9> Basis(const glm::vec3& n);
		glm::vec3 Evaluate(const glm::vec3& n) const;
	};

}
