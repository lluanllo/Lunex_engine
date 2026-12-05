#include "stpch.h"
#include "EnvironmentTexture.h"

#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Renderer/EnvironmentMap.h"
#include "Renderer/SkyboxRenderer.h"
#include "Log/Log.h"

#include <stb_image.h>
#include <glm/gtc/packing.hpp>

#include <algorithm>

namespace Lunex::VulkanScene {

	void EnvironmentTexture::Update() {
		Ref<EnvironmentMap> env = SkyboxRenderer::GetGlobalEnvironment();
		const std::string path = env ? env->GetPath() : std::string();
		if (path == m_Path) return;
		m_Path = path;
		m_Texture.reset();
		m_Luminance.clear();
		m_LuminanceDirty = true;
		if (path.empty()) return;
		int w = 0, h = 0, c = 0;
		stbi_set_flip_vertically_on_load_thread(0);
		float* data = stbi_loadf(path.c_str(), &w, &h, &c, 4);
		stbi_set_flip_vertically_on_load_thread(1);
		if (!data) { LNX_LOG_WARN("Vulkan: could not load HDRI {0}", path); return; }

		// Box-filtered down to at most 2048 wide, as half floats
		int step = 1;
		while (w / step > 2048) step *= 2;
		const int dw = w / step, dh = h / step;
		std::vector<uint16_t> half(static_cast<size_t>(dw) * dh * 4);
		for (int y = 0; y < dh; y++)
			for (int x = 0; x < dw; x++) {
				glm::vec4 sum(0.0f);
				for (int sy = 0; sy < step; sy++)
					for (int sx = 0; sx < step; sx++) {
						const float* p = data + ((static_cast<size_t>(y) * step + sy) * w + (static_cast<size_t>(x) * step + sx)) * 4;
						sum += glm::vec4(p[0], p[1], p[2], 1.0f);
					}
				sum /= static_cast<float>(step * step);
				for (int k = 0; k < 4; k++) half[(static_cast<size_t>(y) * dw + x) * 4 + k] = glm::packHalf1x16(std::min(sum[k], 60000.0f));
			}
		stbi_image_free(data);

		// Luminance, at most 1024 wide
		const int lumStep = std::max(1, dw / 1024);
		m_LumWidth = static_cast<uint32_t>(dw / lumStep);
		m_LumHeight = static_cast<uint32_t>(dh / lumStep);
		m_Luminance.assign(static_cast<size_t>(m_LumWidth) * m_LumHeight, 0.0f);
		for (uint32_t y = 0; y < m_LumHeight; y++)
			for (uint32_t x = 0; x < m_LumWidth; x++) {
				float sum = 0.0f;
				for (int sy = 0; sy < lumStep; sy++)
					for (int sx = 0; sx < lumStep; sx++) {
						const uint16_t* p = &half[((static_cast<size_t>(y) * lumStep + sy) * dw + static_cast<size_t>(x) * lumStep + sx) * 4];
						sum += glm::dot(glm::vec3(glm::unpackHalf1x16(p[0]), glm::unpackHalf1x16(p[1]), glm::unpackHalf1x16(p[2])), glm::vec3(0.2126f, 0.7152f, 0.0722f));
					}
				m_Luminance[static_cast<size_t>(y) * m_LumWidth + x] = sum / static_cast<float>(lumStep * lumStep);
			}

		RHI::TextureDesc desc(dw, dh, RHI::TextureFormat::RGBA16F);
		desc.GenerateMipmaps = true;
		m_Texture = CreateRef<VulkanTexture2D>(desc, half.data(), half.size() * sizeof(uint16_t));
		m_Mips = static_cast<float>(m_Texture->GetMipLevels());
	}

	void EnvironmentTexture::SyncPathTracer(VulkanPathTracer& tracer) {
		if (!m_LuminanceDirty) return;
		m_LuminanceDirty = false;
		tracer.SetEnvironment(m_Luminance.empty() ? 0 : m_LumWidth, m_LumHeight, m_Luminance);
	}

}
