#include "stpch.h"
#include "EnvironmentTexture.h"

#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Renderer/EnvironmentMap.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Textures/TextureDiskCache.h"
#include "Renderer/Textures/TextureLibrary.h"
#include "Renderer/WorldSky.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"

#include <stb_image.h>
#include <glm/gtc/packing.hpp>

#include <algorithm>

namespace Lunex::VulkanScene {

	namespace {
		// Procedural skies are smooth; images keep more of their detail
		constexpr uint32_t kBakeWidth = 1024, kBakeHeight = 512;
		constexpr uint32_t kImageBakeWidth = 2048, kImageBakeHeight = 1024;
		constexpr float kAnimatedBakeSeconds = 1.0f / 20.0f;   // an animated sky is baked again this often
	}

	void EnvironmentTexture::Update(SceneResources& resources) {
		if (!WorldSky::Get().IsEmpty()) {
			if (!m_Path.empty()) { m_Path.clear(); Clear(); }
			UpdateBake(resources);
			return;
		}
		if (m_Baked) { Clear(); m_BakedVersion = m_RequestedVersion = 0; }
		Ref<EnvironmentMap> env = SkyboxRenderer::GetGlobalEnvironment();
		const std::string path = env ? env->GetPath() : std::string();
		const uint32_t version = env ? env->GetVersion() : 0;
		if (path == m_Path && version == m_FileVersion) return;
		m_Path = path;
		m_FileVersion = version;
		Clear();
		if (!path.empty()) LoadFile(path);
	}

	void EnvironmentTexture::Clear() {
		m_Texture.reset();
		m_Light = {};
		m_LightDirty = true;
		m_Baked = false;
		m_Mips = 1.0f;
	}

	void EnvironmentTexture::UpdateBake(SceneResources& resources) {
		const SkyGraph& sky = WorldSky::Get();
		// A finished bake becomes the environment
		if (m_Pending && m_Pending->Ready) {
			if (!m_Pending->Pixels.empty()) {
				Upload(reinterpret_cast<const uint16_t*>(m_Pending->Pixels.data()), m_Pending->Width, m_Pending->Height, std::move(m_Pending->Result));
				m_Baked = true;
			}
			m_Pending.reset();
		}
		if (m_Pending || sky.CodeHash == m_FailedHash) return;   // one bake at a time: slider drags skip the frames in between

		const auto now = std::chrono::steady_clock::now();
		const bool changed = sky.Version != m_RequestedVersion;
		const bool tick = sky.Animated && std::chrono::duration<float>(now - m_LastBake).count() >= kAnimatedBakeSeconds;
		if (!changed && !tick) return;

		auto pending = std::make_shared<PendingBake>();
		const bool images = !sky.Textures.empty();
		const bool recorded = m_Baker.Bake(resources, sky, MaterialGraph::GraphTime(), images ? kImageBakeWidth : kBakeWidth, images ? kImageBakeHeight : kBakeHeight,
			[pending](std::vector<uint8_t>&& pixels, uint32_t w, uint32_t h) {
				pending->Pixels = std::move(pixels);
				pending->Width = w;
				pending->Height = h;
				auto work = [pending] {
					Light& light = pending->Result;
					light = Analyze(reinterpret_cast<const uint16_t*>(pending->Pixels.data()), pending->Width, pending->Height);
					light.Tables = PathTrace::EnvironmentTables::Build(light.Width, light.Height, light.Luminance);
					pending->Ready = true;
				};
				if (JobSystem::IsInitialized()) JobSystem::Get().Schedule(work);
				else work();
			});
		m_RequestedVersion = sky.Version;
		m_LastBake = now;
		if (recorded) m_Pending = std::move(pending);
		else {
			m_FailedHash = sky.CodeHash;
			LNX_LOG_WARN("World: the node graph of the sky does not compile; the environment keeps its last light");
		}
	}

	void EnvironmentTexture::LoadFile(const std::string& path) {
		int w = 0, h = 0, c = 0;
		stbi_set_flip_vertically_on_load_thread(0);
		std::vector<float> prepared;   // (an exported game without the image)
		if (TextureDiskCache::IsStandIn(path)) prepared = TextureLibrary::LinearPixels(path, true, w, h);
		float* data = prepared.empty() ? stbi_loadf(path.c_str(), &w, &h, &c, 4) : prepared.data();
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
		if (prepared.empty()) stbi_image_free(data);
		Upload(half.data(), static_cast<uint32_t>(dw), static_cast<uint32_t>(dh), Analyze(half.data(), static_cast<uint32_t>(dw), static_cast<uint32_t>(dh)));
	}

	EnvironmentTexture::Light EnvironmentTexture::Analyze(const uint16_t* half, uint32_t width, uint32_t height) {
		Light light;
		// Luminance, at most 1024 wide (half as much for a sky without images: it is smooth, and can change many times
		// a second)
		const uint32_t lumStep = std::max(1u, width / (width > kBakeWidth ? 1024 : 512)), shStep = width > kBakeWidth ? 1 : 4;
		light.Width = width / lumStep;
		light.Height = height / lumStep;
		light.Luminance.assign(static_cast<size_t>(light.Width) * light.Height, 0.0f);
		for (uint32_t y = 0; y < light.Height; y++)
			for (uint32_t x = 0; x < light.Width; x++) {
				float sum = 0.0f;
				for (uint32_t sy = 0; sy < lumStep; sy++)
					for (uint32_t sx = 0; sx < lumStep; sx++) {
						const uint16_t* p = &half[((static_cast<size_t>(y) * lumStep + sy) * width + static_cast<size_t>(x) * lumStep + sx) * 4];
						sum += glm::dot(glm::vec3(glm::unpackHalf1x16(p[0]), glm::unpackHalf1x16(p[1]), glm::unpackHalf1x16(p[2])), glm::vec3(0.2126f, 0.7152f, 0.0722f));
					}
				light.Luminance[static_cast<size_t>(y) * light.Width + x] = sum / static_cast<float>(lumStep * lumStep);
			}
		light.Irradiance = IrradianceSH::FromEquirect(width / shStep, height / shStep, [&](uint32_t x, uint32_t y) {
			const uint16_t* p = &half[(static_cast<size_t>(y * shStep + shStep / 2) * width + x * shStep + shStep / 2) * 4];
			return glm::vec3(glm::unpackHalf1x16(p[0]), glm::unpackHalf1x16(p[1]), glm::unpackHalf1x16(p[2]));
		});
		return light;
	}

	void EnvironmentTexture::Upload(const uint16_t* half, uint32_t width, uint32_t height, Light&& light) {
		m_Light = std::move(light);
		m_LightDirty = true;
		RHI::TextureDesc desc(width, height, RHI::TextureFormat::RGBA16F);
		desc.GenerateMipmaps = true;
		m_Texture = CreateRef<VulkanTexture2D>(desc, half, static_cast<size_t>(width) * height * 4 * sizeof(uint16_t));
		m_Mips = static_cast<float>(m_Texture->GetMipLevels());
	}

	void EnvironmentTexture::SyncPathTracer(VulkanPathTracer& tracer) {
		if (!m_LightDirty) return;
		m_LightDirty = false;
		if (!m_Light.Tables) m_Light.Tables = PathTrace::EnvironmentTables::Build(m_Light.Width, m_Light.Height, m_Light.Luminance);
		tracer.SetEnvironment(std::move(*m_Light.Tables));
		m_Light.Tables.reset();   // the luminance stays, for a path tracer that starts later
	}

}
