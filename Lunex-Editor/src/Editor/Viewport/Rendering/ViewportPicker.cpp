#include "stpch.h"
#include "ViewportPicker.h"

#include "Scene/Scene.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex::ViewportPicker {

	namespace {
		constexpr int kEntityIDAttachment = 1;
		constexpr int kNoEntity = -1;

		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		Entity ToEntity(int id, Scene& scene) {
			return id == kNoEntity ? Entity() : Entity(static_cast<entt::entity>(id), &scene);
		}
	}

	std::optional<glm::ivec2> MousePixel(const glm::vec2& boundsMin, const glm::vec2& boundsMax) {
		const ImVec2 mouse = ImGui::GetMousePos();
		const glm::vec2 size = boundsMax - boundsMin;
		const int x = static_cast<int>(mouse.x - boundsMin.x);
		const int y = static_cast<int>(size.y - (mouse.y - boundsMin.y));
		if (x < 0 || y < 0 || x >= static_cast<int>(size.x) || y >= static_cast<int>(size.y)) return std::nullopt;
		return glm::ivec2(x, y);
	}

	Entity HoveredEntity(Scene& scene, Framebuffer& target, const std::optional<glm::ivec2>& mouse) {
		if (IsVulkan()) return ToEntity(VulkanSceneRenderer::Get().GetPickedEntity(), scene);
		if (!mouse) return Entity();

		// Meshes write their IDs into the G-Buffer, billboards and sprites into the viewport framebuffer
		int id = DeferredRenderer::IsEnabled() ? DeferredRenderer::ReadEntityID(mouse->x, mouse->y) : kNoEntity;
		if (id == kNoEntity) id = target.ReadPixel(kEntityIDAttachment, mouse->x, mouse->y);
		return ToEntity(id, scene);
	}

	bool BoxEntities(Framebuffer& target, const std::optional<glm::ivec4>& glRequest, std::vector<int>& ids) {
		ids.clear();
		if (IsVulkan()) return VulkanSceneRenderer::Get().TakePickedRegion(ids);
		if (!glRequest) return false;

		const glm::ivec4 r = *glRequest;
		if (DeferredRenderer::IsEnabled()) ids = DeferredRenderer::ReadEntityIDs(r.x, r.y, r.z, r.w);
		const std::vector<int> sprites = target.ReadIntegers(kEntityIDAttachment, r.x, r.y, r.z, r.w);
		ids.insert(ids.end(), sprites.begin(), sprites.end());
		std::sort(ids.begin(), ids.end());
		ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
		ids.erase(std::remove(ids.begin(), ids.end(), kNoEntity), ids.end());
		return true;
	}

}
