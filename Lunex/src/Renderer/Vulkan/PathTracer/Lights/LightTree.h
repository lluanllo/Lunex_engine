#pragma once

/**
 * @file LightTree.h
 * @brief Emissive instances of a frame as lights: picked by power (probability + CDF) or through a
 * light tree. The tree halves the lights along the longest side, over and over; its top is cut
 * in up to 16 small trees (the biggest boxes are opened first).
 */

#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"

#include <utility>
#include <vector>

namespace Lunex::PathTrace {

	struct EmissiveLights {
		std::vector<GPUEmissive> Lights;
		std::vector<float> Power;
		std::vector<std::pair<glm::vec3, glm::vec3>> Boxes;   // center, half size
	};

	struct LightTree {
		std::vector<GPULightNode> Nodes = std::vector<GPULightNode>(1);
		uint32_t Cut = 0;                                    // roots of the small trees (0 = no tree)
	};

	// Probability and CDF of every light, by power
	void NormalizeLightPower(EmissiveLights& lights);
	// Tree over the first `count` lights (writes their Trail)
	LightTree BuildLightTree(EmissiveLights& lights, uint32_t count);

}
