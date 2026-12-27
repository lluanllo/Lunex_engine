#include "stpch.h"
#include "TraceView.h"

namespace Lunex::PathTrace {

	bool TraceView::Create(VkDescriptorSetLayout set0Layout) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		for (FrameSlot& s : Slots) {
			const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 28 },
				{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kImageSlots + 5 + kGasImages }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kImageSlots } };
			VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
			pool.maxSets = 1;
			pool.poolSizeCount = 4;
			pool.pPoolSizes = sizes;
			vkCreateDescriptorPool(dev, &pool, nullptr, &s.Pool);
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = s.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &set0Layout;
			if (vkAllocateDescriptorSets(dev, &alloc, &s.Set) != VK_SUCCESS) return false;
			VkQueryPoolCreateInfo times{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
			times.queryType = VK_QUERY_TYPE_TIMESTAMP;
			times.queryCount = kTimes;
			vkCreateQueryPool(dev, &times, nullptr, &s.Times);
		}
		return true;
	}

	namespace {
		// Read or written with ray reconstruction too: what is traced, its inputs, and the image that comes out
		bool WithoutFilter(int image) {
			switch (image) {
				case Diff: case Spec: case Emit: case DAlb: case SAlb: case Guide0: case Guide1: case Motion: case Sun: case Out: case Aux:
				case RrColor: case RrDiffuseAlbedo: case RrSpecularAlbedo: case RrNormals: case RrDepth: return true;
				default: return false;
			}
		}
	}

	void TraceView::EnsureImages(uint32_t w, uint32_t h, bool filter) {
		if (Width == w && Height == h && FilterImages == filter && Images[Out]) return;
		FilterImages = filter;
		Width = w;
		Height = h;
		for (int i = 0; i < ImageCount; i++) {
			RHI::TextureFormat format = RHI::TextureFormat::RGBA16F;
			if (i == Guide0 || i == Guide1 || i == Accum) format = RHI::TextureFormat::RGBA32F;
			if (i == Aux || i == FilterGuide0 || i == FilterGuide1) format = RHI::TextureFormat::RG32F;
			if (i == Change) format = RHI::TextureFormat::RGBA8;
			const bool half = i == ChangeD || i == ChangeS || i == Change;
			const bool whole = filter || WithoutFilter(i);
			RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(!whole ? 1 : half ? (w + 1) / 2 : w, !whole ? 1 : half ? (h + 1) / 2 + (h + 15) / 16 + 1 : h, format);
			desc.IsStorage = true;
			Images[i] = CreateRef<VulkanTexture2D>(desc);
		}
		HistoryValid = TaaValid = ReconstructionValid = false;
		Accumulated = StillFrames = 0;
		StateHash = 0;
	}

	void TraceView::ResetHistory() {
		HistoryValid = TaaValid = LensResolved = ReconstructionValid = false;
		StateHash = 0;
		Accumulated = 0;
	}

}
