#include "stpch.h"
#include "ViewPicking.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/ViewTargets.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		void CopyEntities(VkCommandBuffer cmd, ViewTargets& targets, VkBuffer dst, int x, int y, uint32_t w, uint32_t h) {
			targets.Entity->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkBufferImageCopy copy{};
			copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
			// GL-order rows: row 0 is the bottom of the view, like the pick coordinates
			copy.imageOffset = { x, y, 0 };
			copy.imageExtent = { w, h, 1 };
			vkCmdCopyImageToBuffer(cmd, targets.Entity->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, 1, &copy);
		}
	}

	void CollectPicks(FrameResources& fr, bool store, const PickResults& results) {
		if (fr.ReadbackPending) {
			if (store) std::memcpy(results.HoveredEntity, fr.Readback.Memory.Mapped, sizeof(int));
			fr.ReadbackPending = false;
		}
		if (fr.RegionPending.z > 0) {
			if (store) {
				const int* ids = static_cast<const int*>(fr.RegionReadback.Memory.Mapped);
				std::vector<int> found(ids, ids + static_cast<size_t>(fr.RegionPending.z) * static_cast<size_t>(fr.RegionPending.w));
				std::sort(found.begin(), found.end());
				found.erase(std::unique(found.begin(), found.end()), found.end());
				found.erase(std::remove(found.begin(), found.end(), -1), found.end());
				*results.Region = std::move(found);
				*results.RegionReady = true;
			}
			fr.RegionPending = glm::ivec4(0);
		}
	}

	void RequestPicks(VkCommandBuffer cmd, ViewTargets& targets, FrameResources& fr, const VulkanRenderView& view, const PickResults& results) {
		const int W = static_cast<int>(view.Width), H = static_cast<int>(view.Height);
		if (view.PickX >= 0 && view.PickY >= 0 && view.PickX < W && view.PickY < H) {
			CopyEntities(cmd, targets, fr.Readback.Handle, view.PickX, view.PickY, 1, 1);
			fr.ReadbackPending = true;
		}
		else *results.HoveredEntity = -1;

		if (view.PickRect.z <= 0 || view.PickRect.w <= 0) return;
		const int x0 = std::clamp(view.PickRect.x, 0, W), y0 = std::clamp(view.PickRect.y, 0, H);
		const int x1 = std::clamp(view.PickRect.x + view.PickRect.z, 0, W), y1 = std::clamp(view.PickRect.y + view.PickRect.w, 0, H);
		if (x1 <= x0 || y1 <= y0) return;
		const VkDeviceSize size = static_cast<VkDeviceSize>(x1 - x0) * static_cast<VkDeviceSize>(y1 - y0) * sizeof(int);
		if (fr.RegionReadback.Size < size) {
			DestroyBuffer(fr.RegionReadback);
			fr.RegionReadback = CreateHostBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		}
		CopyEntities(cmd, targets, fr.RegionReadback.Handle, x0, y0, static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0));
		fr.RegionPending = glm::ivec4(x0, y0, x1 - x0, y1 - y0);
	}

}
