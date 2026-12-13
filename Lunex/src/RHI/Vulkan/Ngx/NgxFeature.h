#pragma once

/**
 * @file NgxFeature.h
 * @brief What every NGX feature (DLSS super resolution, ray reconstruction) shares: its handle,
 * when it is made again, and its release (deferred while frames in flight may use it, right away
 * when NGX shuts down). The features add their own creation and evaluation.
 */

#include "RHI/Vulkan/Ngx/NgxRuntime.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <vulkan/vulkan.h>

struct NVSDK_NGX_Handle;

namespace Lunex::RHI::Vk::Ngx {

	// An image given to NGX
	struct DlssImage {
		VkImage Image = VK_NULL_HANDLE;
		VkImageView View = VK_NULL_HANDLE;
		VkFormat Format = VK_FORMAT_UNDEFINED;
		uint32_t Width = 0, Height = 0;
		bool Depth = false;

		static DlssImage Of(const VulkanTexture2D& t) {
			return { t.GetImage(), t.GetView(), t.GetVkFormat(), t.GetWidth(), t.GetHeight(), t.IsDepthFormat() };
		}
	};

	// What a feature is made for: made again when any of it changes
	struct NgxFeatureKey {
		uint32_t RenderWidth = 0, RenderHeight = 0, OutputWidth = 0, OutputHeight = 0;
		DlssQuality Quality = DlssQuality::Quality;
		int Model = 0;   // DlssModel
		bool operator==(const NgxFeatureKey& o) const {
			return RenderWidth == o.RenderWidth && RenderHeight == o.RenderHeight && OutputWidth == o.OutputWidth && OutputHeight == o.OutputHeight && Quality == o.Quality && Model == o.Model;
		}
	};

	class NgxFeature {
	public:
		NgxFeature() = default;
		virtual ~NgxFeature();
		NgxFeature(const NgxFeature&) = delete;
		NgxFeature& operator=(const NgxFeature&) = delete;

		// Once the GPU is done with it
		void Release();
		// Right away: the device is idle (NGX shutting down)
		void ReleaseNow();
		bool IsCreated() const { return m_Handle != nullptr; }

	protected:
		// True when it already exists for `key`, or failed for it (not tried every frame). Otherwise the
		// old one is released and the caller creates it: Adopt with the result
		bool IsCurrent(const NgxFeatureKey& key) const { return key == m_Key && (m_Handle || m_Failed); }
		void BeginCreate(const NgxFeatureKey& key);
		bool Adopt(NVSDK_NGX_Handle* handle);
		// Only the first one (they repeat every frame)
		void LogEvaluationFailure(const char* feature, uint32_t result);

		NVSDK_NGX_Handle* m_Handle = nullptr;
		NgxFeatureKey m_Key;

	private:
		bool m_Failed = false;
		bool m_LoggedFailure = false;
	};

}
