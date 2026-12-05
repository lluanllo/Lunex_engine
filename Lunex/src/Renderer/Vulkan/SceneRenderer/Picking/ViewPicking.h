#pragma once

/**
 * @file ViewPicking.h
 * @brief Entity IDs read back from the editor view: the pixel under the mouse and the
 * rectangle of a box selection. Copied with the frame's commands, read when the same view slot
 * comes back (a frame or two late).
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <vector>

namespace Lunex {
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	struct FrameResources;
	struct ViewTargets;

	struct PickResults {
		int* HoveredEntity = nullptr;         // -1 = none
		std::vector<int>* Region = nullptr;   // sorted, unique, without -1
		bool* RegionReady = nullptr;
	};

	// Results of the previous use of this slot (`store` false: discarded)
	void CollectPicks(FrameResources& frame, bool store, const PickResults& results);

	// Copies the requested pixel / rectangle of the entity image (after the last pass); no
	// pixel requested: the hovered entity becomes -1 now
	void RequestPicks(VkCommandBuffer cmd, ViewTargets& targets, FrameResources& frame, const VulkanRenderView& view, const PickResults& results);

}
