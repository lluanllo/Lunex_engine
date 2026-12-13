#include "stpch.h"
#include "CameraPreviewOverlay.h"

#include "Renderer/FrameBuffer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kPadding = 16.0f;
		constexpr float kShadowOffset = 4.0f;
		constexpr float kShadowBlur = 8.0f;
	}

	void CameraPreviewOverlay::Draw(const Ref<Framebuffer>& preview, const ViewportRect& viewport) {
		if (!preview) return;
		const auto& spec = preview->GetSpecification();
		const ImVec2 size(static_cast<float>(spec.Width), static_cast<float>(spec.Height));
		const ImVec2 min(viewport.Max.x - size.x - kPadding, viewport.Max.y - size.y - kPadding);
		const ImVec2 max(min.x + size.x, min.y + size.y);

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(ImVec2(min.x + kShadowOffset, min.y + kShadowOffset),
			ImVec2(max.x + kShadowOffset + kShadowBlur, max.y + kShadowOffset + kShadowBlur), IM_COL32(0, 0, 0, 102), 6.0f);

		const uint64_t textureID = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan
			? VulkanSceneRenderer::Get().GetOutputTextureID(1)
			: preview->GetColorAttachmentRendererID();
		if (textureID != 0)
			dl->AddImage(reinterpret_cast<void*>(textureID), min, max, ImVec2(0, 1), ImVec2(1, 0));   // GL rows: flipped
		dl->AddRect(min, max, IM_COL32(66, 66, 66, 153), 0.0f, 0, 1.0f);
	}

}
