#pragma once

/**
 * @file EnvironmentSampling.h
 * @brief Importance sampling of the environment (equirectangular HDRI): row and column CDFs, the
 * density of every texel and where every search starts, in one buffer that begins with the Sobol
 * points of every byte of the index (see rnd4 in the shaders). Also the sky brighter than a level,
 * for the photons of the caustics.
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <vector>

namespace Lunex::PathTrace {

	class EnvironmentSampling {
	public:
		// The Sobol table alone (no environment yet)
		void Create();
		// Luminance of the environment (w x h); nothing to sample when empty or black
		void Set(uint32_t w, uint32_t h, const std::vector<float>& luminance);

		// Read by the shaders (binding 7); its start is also the zero CDF of instances that do not emit
		const Buf& GetBuffer() const { return m_Cdf; }
		uint32_t GetWidth() const { return m_Width; }
		uint32_t GetHeight() const { return m_Height; }
		float GetIntegral() const { return m_Integral; }
		// Light of the sky above `level` (luminance times solid angle, less the level)
		float Excess(float level) const;

	private:
		std::vector<float> m_Sobol;
		Buf m_Cdf;
		uint32_t m_Width = 0, m_Height = 0;
		float m_Integral = 0.0f;
		// Luminance of the bright texels in order, what is above each one
		std::vector<float> m_Sorted, m_SumL, m_SumW;
	};

}
