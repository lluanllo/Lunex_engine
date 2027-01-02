#pragma once

/**
 * @file GasGatherer.h
 * @brief The gas domains of the scene (the nearest kMaxGasDomains) with what feeds them and what stands in their way,
 * and the light their fire gives.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

namespace Lunex {
	class Scene;
	struct ViewFrustum;
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	class GasSimulation;
	class LiquidSimulation;

	// Gases and liquids. After GatherLights: a domain knows the sun and its own light
	void GatherGas(Scene& scene, const VulkanRenderView& view, const ViewFrustum& frustum, const GasSimulation& gas, const LiquidSimulation& liquid, SceneFrameData& data);

	// One point light per domain that burns, into data.Lights
	void GatherGasLights(Scene& scene, const VulkanRenderView& view, const GasSimulation& gas, SceneFrameData& data);

}
