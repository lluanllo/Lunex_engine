#pragma once

/**
 * @file VolumeGatherer.h
 * @brief The local volumes a view draws: Volume components (a box or sphere of the entity's transform)
 * and particle systems in Volume mode (a puff per particle, inside the box around them). At most
 * kMaxVolumes, the nearest to the camera first. And the clouds of the sky (the first enabled ones).
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

namespace Lunex {
	class Scene;
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	void GatherVolumes(Scene& scene, const VulkanRenderView& view, SceneFrameData& data);

	// The buffer of shared/local_volumes.glsl: header, the volumes, their particles
	void PackVolumes(const SceneFrameData& data, std::vector<uint8_t>& bytes);

}
