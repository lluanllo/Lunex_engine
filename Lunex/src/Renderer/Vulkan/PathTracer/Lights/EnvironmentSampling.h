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

	// What the path tracer samples a sky with, worked out from its luminance. Building it takes some
	// milliseconds and touches nothing else: any thread can do it
	struct EnvironmentTables {
		uint32_t Width = 0, Height = 0;   // 0: nothing to sample (empty or black)
		float Integral = 0.0f;
		std::vector<float> Cdf;           // room for the Sobol points first
		// Luminance of the bright texels in order, what is above each one
		std::vector<float> Sorted, SumL, SumW;

		static EnvironmentTables Build(uint32_t w, uint32_t h, const std::vector<float>& luminance);
	};

	class EnvironmentSampling {
	public:
		// The Sobol table alone (no environment yet)
		void Create();
		void Set(EnvironmentTables&& tables);

		// Read by the shaders (binding 7); its start is also the zero CDF of instances that do not emit
		const Buf& GetBuffer() const { return m_Cdf; }
		uint32_t GetWidth() const { return m_Tables.Width; }
		uint32_t GetHeight() const { return m_Tables.Height; }
		float GetIntegral() const { return m_Tables.Integral; }
		// Light of the sky above `level` (luminance times solid angle, less the level)
		float Excess(float level) const;

	private:
		std::vector<float> m_Sobol;
		Buf m_Cdf;
		EnvironmentTables m_Tables;   // its CDF lives in m_Cdf
	};

}
