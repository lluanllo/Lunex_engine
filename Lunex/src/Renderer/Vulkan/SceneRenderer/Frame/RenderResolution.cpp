#include "stpch.h"
#include "RenderResolution.h"

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Quality.h"

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		constexpr int kAntiAliasingDlss = 3, kAntiAliasingUpscaler = 4;
		constexpr uint32_t kMinUpscaledSize = 32;
	}

	RenderResolution ChooseRenderResolution(const VulkanRenderView& view, bool pathTrace) {
		RenderResolution res;
		res.Width = view.Width;
		res.Height = view.Height;
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		// Path traced views accumulate on their own; previews stay simple
		const bool wanted = view.PostProcess && (pp.AntiAliasing == kAntiAliasingDlss || pp.AntiAliasing == kAntiAliasingUpscaler) &&
			!pathTrace && view.ViewID < kPreviewFirstView && view.Width >= kMinUpscaledSize && view.Height >= kMinUpscaledSize;
		if (!wanted) return res;
		const bool dlss = pp.AntiAliasing == kAntiAliasingDlss && RHI::Vk::Ngx::IsDlssAvailable();
		res.Method = dlss ? Upscaler::Dlss : Upscaler::Temporal;
		const int mode = Quality::UpscaleMode(pp.DlssQuality, Quality::Get().RasterResolution);
		res.Quality = static_cast<RHI::Vk::Ngx::DlssQuality>(mode);
		res.Model = std::clamp(pp.DlssModel, 0, 1);
		uint32_t w = view.Width, h = view.Height;
		if (!dlss) {
			res.Width = std::max(1u, static_cast<uint32_t>(std::lround(view.Width * Quality::UpscaleModeScale(mode))));
			res.Height = std::max(1u, static_cast<uint32_t>(std::lround(view.Height * Quality::UpscaleModeScale(mode))));
		}
		else if (RHI::Vk::Ngx::GetDlssRenderSize(view.Width, view.Height, res.Quality, w, h)) {
			res.Width = std::clamp(w, 1u, view.Width);
			res.Height = std::clamp(h, 1u, view.Height);
		}
		// NVIDIA's advice: 8 phases per output pixel area covered by one render pixel
		const float scale = static_cast<float>(view.Width) / static_cast<float>(res.Width);
		res.JitterPhases = std::max(8u, static_cast<uint32_t>(std::ceil(8.0f * scale * scale)));
		return res;
	}

}
