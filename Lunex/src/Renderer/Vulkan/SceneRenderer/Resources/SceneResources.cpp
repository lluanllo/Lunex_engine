#include "stpch.h"
#include "SceneResources.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/GpuTimer.h"

#include "Log/Log.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace Lunex::VulkanScene {

	namespace {

		Ref<VulkanTexture2D> SolidTexture(uint32_t rgba) {
			RHI::TextureDesc desc(1, 1, RHI::TextureFormat::RGBA8);
			return CreateRef<VulkanTexture2D>(desc, &rgba, sizeof(rgba));
		}

		// Descriptor pools of each view slot (reset every frame) and the picking readback buffers
		void CreateFrameResources(SceneResources& r) {
			const VkDevice dev = VulkanContext::Get().GetDevice();
			const VkDescriptorPoolSize sizes[] = {
				{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 24 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 60 + (3 * 9 + 2) * static_cast<uint32_t>(kMaxEmitters) + 2 * kMaxWaters + 5 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 4 },
				{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512 * 32 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 62 } };
			// Preview slots draw one object without 2D batches: small pools
			const VkDescriptorPoolSize previewSizes[] = {
				{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 32 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 4 },
				{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64 * 32 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 16 } };
			for (uint32_t v = 0; v < kMaxViews; v++)
				for (auto& f : r.Views[v].Frames) {
					const bool preview = v >= kPreviewFirstView;
					VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
					pool.maxSets = preview ? 64 : 600 + 4 * static_cast<uint32_t>(kMaxEmitters) + kMaxWaters + 1;
					pool.poolSizeCount = 5;
					pool.pPoolSizes = preview ? previewSizes : sizes;
					vkCreateDescriptorPool(dev, &pool, nullptr, &f.Pool);
					f.Readback = CreateHostBuffer(16, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
				}
		}

		Buffer CreateQuadIndices() {
			std::vector<uint32_t> indices(kMaxQuads2D * 6);
			for (uint32_t q = 0; q < kMaxQuads2D; q++) {
				const uint32_t v = q * 4;
				const uint32_t idx[6] = { v, v + 1, v + 2, v + 2, v + 3, v };
				std::memcpy(&indices[q * 6], idx, sizeof(idx));
			}
			return UploadStatic(indices.data(), indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
		}

		bool Create(SceneResources& r) {
			auto& ctx = VulkanContext::Get();
			if (!r.Pipelines.Create()) return false;
			r.StorageAlign = std::max<VkDeviceSize>(ctx.GetProperties().limits.minStorageBufferOffsetAlignment, 16);
			r.EnsureSunShadow(256);   // (its size once a sun casts shadows)
			CreateFrameResources(r);
			if (ctx.GetProperties().limits.timestampComputeAndGraphics) {
				VkQueryPoolCreateInfo query{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
				query.queryType = VK_QUERY_TYPE_TIMESTAMP;
				query.queryCount = kTimerStamps * kFramesInFlight * kMaxViews;   // Frame/GpuTimer
				vkCreateQueryPool(ctx.GetDevice(), &query, nullptr, &r.Timestamps);
			}
			r.QuadIndices = CreateQuadIndices();
			r.White = SolidTexture(0xFFFFFFFF);
			r.FlatNormal = SolidTexture(0xFFFF8080);
			r.Black = SolidTexture(0xFF000000);
			r.MaterialSets.Create(r.Pipelines.Set1Layout, r.White.get(), r.FlatNormal.get());
			r.Volumes.EnsureResources();   // (its atlas is in every frame's set 0)
			if (!r.Clouds.EnsureResources()) return false;   // (its shadow map too)
			r.Smoke.Create();
			LNX_LOG_INFO("Vulkan scene renderer ready");
			return true;
		}

	}

	void SceneResources::EnsureSunShadow(uint32_t cascadeSize) {
		SunShadowFrame = FrameCounter;
		const uint32_t size = cascadeSize * 2;
		if (Shadow && Shadow->GetWidth() == size) return;
		Shadow = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(size, size, RHI::TextureFormat::Depth32F));
	}

	void SceneResources::EnsureLocalShadowAtlas(uint32_t size) {
		LocalShadowFrame = FrameCounter;
		if (LocalShadow && LocalShadow->GetWidth() == size) return;
		LocalShadow = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(size, size, RHI::TextureFormat::Depth32F));
		LocalShadowStatic = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(size, size, RHI::TextureFormat::Depth32F));
		LocalShadowTiles.Invalidate();
	}

	void SceneResources::ReleaseIdleShadows() {
		constexpr uint64_t kIdleFrames = 240;
		constexpr uint32_t kPlaceholder = 64;   // the descriptors always name a sun map
		if (LocalShadow && FrameCounter > LocalShadowFrame + kIdleFrames) {
			LocalShadow.reset();
			LocalShadowStatic.reset();
			LocalShadowTiles.Invalidate();
		}
		if (Shadow && Shadow->GetWidth() > kPlaceholder && FrameCounter > SunShadowFrame + kIdleFrames)
			Shadow = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(kPlaceholder, kPlaceholder, RHI::TextureFormat::Depth32F));
	}

	SceneResources& Resources() {
		static SceneResources& r = *new SceneResources();
		return r;
	}

	bool EnsureResources() {
		SceneResources& r = Resources();
		if (!r.Initialized) {
			r.Initialized = true;
			if (!Create(r)) { r.Failed = true; LNX_LOG_ERROR("Vulkan scene renderer could not start"); }
		}
		return !r.Failed;
	}

}
