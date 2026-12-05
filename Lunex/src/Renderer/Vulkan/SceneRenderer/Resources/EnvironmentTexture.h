#pragma once

/**
 * @file EnvironmentTexture.h
 * @brief The scene's HDRI as a mipmapped RGBA16F equirect (max 2048 wide: sky + image based
 * lighting), and its luminance, which the path tracer samples the environment with.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <string>
#include <vector>

namespace Lunex {
	class VulkanPathTracer;
}

namespace Lunex::VulkanScene {

	class EnvironmentTexture {
	public:
		// Reloads when the global environment changed (none: no texture)
		void Update();
		// Hands the luminance to the path tracer when it changed since the last call
		void SyncPathTracer(VulkanPathTracer& tracer);

		VulkanTexture2D* GetTexture() const { return m_Texture.get(); }
		float GetMipCount() const { return m_Mips; }

	private:
		Ref<VulkanTexture2D> m_Texture;
		std::string m_Path;
		float m_Mips = 1.0f;
		std::vector<float> m_Luminance;
		uint32_t m_LumWidth = 0, m_LumHeight = 0;
		bool m_LuminanceDirty = true;
	};

}
