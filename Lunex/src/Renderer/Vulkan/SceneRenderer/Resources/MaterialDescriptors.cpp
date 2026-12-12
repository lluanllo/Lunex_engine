#include "stpch.h"
#include "MaterialDescriptors.h"

#include "Renderer/Texture.h"

namespace Lunex::VulkanScene {

	VulkanTexture2D* ToVulkan(const Ref<Texture2D>& t) {
		if (!t || !t->IsLoaded()) return nullptr;
		// An image without memory in a descriptor loses the device: such slots take the default
		auto* texture = dynamic_cast<VulkanTexture2D*>(t->GetRHITexture());
		return texture && texture->IsValid() ? texture : nullptr;
	}

	void MaterialDescriptorCache::Create(VkDescriptorSetLayout layout, VulkanTexture2D* white, VulkanTexture2D* flatNormal) {
		m_Layout = layout;
		m_White = white;
		m_FlatNormal = flatNormal;
		const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4096 * kMaterialTextures } };
		VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.maxSets = 4096;
		pool.poolSizeCount = 1;
		pool.pPoolSizes = sizes;
		vkCreateDescriptorPool(VulkanContext::Get().GetDevice(), &pool, nullptr, &m_Pool);
	}

	VkDescriptorSet MaterialDescriptorCache::Get(VulkanTexture2D* const* tex, uint32_t count, bool flatNormalAt1) {
		VulkanTexture2D* slots[kMaterialTextures] = {};
		for (uint32_t i = 0; i < count && i < kMaterialTextures; i++) slots[i] = tex[i];
		size_t key = flatNormalAt1 ? 1469598103934665603ull : 7809847782465536322ull;
		// Keyed by image serials: a view handle can be reused by the driver after a resize or
		// reload, which made a cached set point at a destroyed image (crash resizing the viewport)
		for (uint32_t i = 0; i < kMaterialTextures; i++) key = (key ^ static_cast<size_t>(slots[i] ? slots[i]->GetSerial() : 0)) * 1099511628211ull;
		auto it = m_Sets.find(key);
		if (it != m_Sets.end()) return it->second;
		auto& ctx = VulkanContext::Get();
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = m_Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_Layout;
		VkDescriptorSet set = VK_NULL_HANDLE;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) {
			// Pool full (textures reloaded many times): start over. Sets still referenced by
			// in-flight frames stay valid until the reset, which waits for the device first.
			vkDeviceWaitIdle(ctx.GetDevice());
			vkResetDescriptorPool(ctx.GetDevice(), m_Pool, 0);
			m_Sets.clear();
			vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set);
		}
		VkDescriptorImageInfo images[kMaterialTextures];
		VkWriteDescriptorSet writes[kMaterialTextures];
		for (uint32_t i = 0; i < kMaterialTextures; i++) {
			VulkanTexture2D* t = slots[i] ? slots[i] : ((i == 1 && flatNormalAt1) ? m_FlatNormal : m_White);
			images[i] = { t->GetDefaultSampler(), t->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
		}
		vkUpdateDescriptorSets(ctx.GetDevice(), kMaterialTextures, writes, 0, nullptr);
		m_Sets[key] = set;
		return set;
	}

	VkDescriptorSet PackClassicMaterial(GPUMaterial& out, const MaterialAsset::MaterialUniformData& u, const Ref<MaterialAsset>& asset,
		MaterialDescriptorCache& sets, VulkanTexture2D** outTextures) {
		out.Albedo = u.Albedo;
		out.Emission = glm::vec4(u.EmissionColor * u.EmissionIntensity, u.RoughnessMultiplier);
		out.Params = glm::vec4(u.Metallic, u.Roughness, u.NormalIntensity, u.Specular);
		out.UV = (u.UVTilingOffset.x == 0.0f && u.UVTilingOffset.y == 0.0f) ? glm::vec4(1, 1, 0, 0) : u.UVTilingOffset;
		out.Subsurface = glm::vec4(glm::vec3(u.SubsurfaceColorAmount), u.MetallicMultiplier);
		out.Extra = glm::vec4(u.SubsurfaceColorAmount.a, 0.0f, 0.0f, 0.0f);
		VulkanTexture2D* tex[7] = {};
		if (asset) {
			tex[0] = u.UseAlbedoMap ? ToVulkan(asset->GetAlbedoMap()) : nullptr;
			tex[1] = u.UseNormalMap ? ToVulkan(asset->GetNormalMap()) : nullptr;
			tex[2] = u.UseMetallicMap ? ToVulkan(asset->GetMetallicMap()) : nullptr;
			tex[3] = u.UseRoughnessMap ? ToVulkan(asset->GetRoughnessMap()) : nullptr;
			tex[4] = u.UseAOMap ? ToVulkan(asset->GetAOMap()) : nullptr;
			tex[5] = u.UseEmissionMap ? ToVulkan(asset->GetEmissionMap()) : nullptr;
			tex[6] = u.UseLayeredTexture ? ToVulkan(asset->GetLayeredTextureConfig().Texture) : nullptr;
		}
		out.Maps = glm::ivec4(tex[0] != nullptr, tex[1] != nullptr, tex[2] != nullptr, tex[3] != nullptr);
		const int layeredFlags = (u.LayeredUseMetallic ? 1 : 0) | (u.LayeredUseRoughness ? 2 : 0) | (u.LayeredUseAO ? 4 : 0) |
			((u.LayeredMetallicChannel & 3) << 4) | ((u.LayeredRoughnessChannel & 3) << 6) | ((u.LayeredAOChannel & 3) << 8);
		out.Maps2 = glm::ivec4(tex[4] != nullptr, tex[5] != nullptr, tex[6] != nullptr, layeredFlags);
		if (outTextures) for (int i = 0; i < 7; i++) outTextures[i] = tex[i];
		return sets.Get(tex, 7, true);
	}

}
