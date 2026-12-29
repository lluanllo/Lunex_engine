#pragma once

/**
 * @file EnvironmentTexture.h
 * @brief The light around the scene as a mipmapped RGBA16F equirect (max 2048 wide: sky + image
 * based lighting), and its luminance, which the path tracer samples the environment with.
 *
 * It comes from the HDRI file the sky renderer holds or, when the World is a node graph (WorldSky),
 * from that graph baked by SkyBaker. Both go through Analyze and Upload.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/SkyBaker.h"
#include "RHI/Vulkan/VulkanTexture.h"
#include "Renderer/Lighting/IrradianceSH.h"
#include "Renderer/Vulkan/PathTracer/Lights/EnvironmentSampling.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lunex {
	class VulkanPathTracer;
}

namespace Lunex::VulkanScene {

	struct SceneResources;

	class EnvironmentTexture {
	public:
		// Follows the world: loads the HDRI file when it changed, or bakes the World graph when it changed
		// (records into the current frame; the result arrives some frames later)
		void Update(SceneResources& resources);
		// Hands the luminance to the path tracer when it changed since the last call
		void SyncPathTracer(VulkanPathTracer& tracer);

		VulkanTexture2D* GetTexture() const { return m_Texture.get(); }
		float GetMipCount() const { return m_Mips; }
		// Diffuse light of the environment (raster image based lighting)
		const IrradianceSH& GetIrradiance() const { return m_Light.Irradiance; }
		// The texture is the baked World graph: its light is final (no intensity or rotation of an HDRI on top)
		bool IsBaked() const { return m_Baked; }

	private:
		// What the renderers need to know of a sky besides its image. It takes some milliseconds to work out
		struct Light {
			IrradianceSH Irradiance;
			std::vector<float> Luminance;
			uint32_t Width = 0, Height = 0;                           // of the luminance
			std::optional<PathTrace::EnvironmentTables> Tables;       // empty: built when the path tracer asks
		};
		// A bake the GPU is finishing: filled by the readback, then by a job that works out its light (a sky
		// with its time running is baked many times a second: the frame cannot wait for that)
		struct PendingBake {
			std::vector<uint8_t> Pixels;
			uint32_t Width = 0, Height = 0;
			Light Result;
			std::atomic<bool> Ready = false;
		};

		void LoadFile(const std::string& path);
		void UpdateBake(SceneResources& resources);
		// RGBA half floats, row 0 = straight up, at most 2048 wide
		static Light Analyze(const uint16_t* half, uint32_t width, uint32_t height);
		void Upload(const uint16_t* half, uint32_t width, uint32_t height, Light&& light);
		void Clear();

		Ref<VulkanTexture2D> m_Texture;
		std::string m_Path;
		uint32_t m_FileVersion = 0;   // EnvironmentMap::GetVersion of what is loaded
		float m_Mips = 1.0f;
		bool m_Baked = false;
		Light m_Light;
		bool m_LightDirty = true;     // the path tracer has not got it yet

		SkyBaker m_Baker;
		std::shared_ptr<PendingBake> m_Pending;      // null: no bake in flight
		uint64_t m_BakedVersion = 0, m_RequestedVersion = 0;
		uint64_t m_FailedHash = 0;                   // its shader did not compile: not tried again
		std::chrono::steady_clock::time_point m_LastBake{};
	};

}
