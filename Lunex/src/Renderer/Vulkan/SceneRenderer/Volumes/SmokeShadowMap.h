#pragma once

/**
 * @file SmokeShadowMap.h
 * @brief The shadow that smoke (gas domains and GPU particles that cast one) throws on the scene and on itself: an image seen
 * from the sun that fits what casts it. Each pixel adds up how much light the smoke along its ray stops, and that times
 * its depth and its square; from the three, SmokeShadow (raster/lib/shading.glsl) knows how much of it a point has in front.
 *
 * Drawn before the lighting with the gas and the particles as the last frame left them.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <glm/glm.hpp>

namespace Lunex::VulkanScene {

	struct FrameUBO;
	struct SceneFrameData;

	class SmokeShadowMap {
	public:
		static constexpr VkFormat kFormat = VK_FORMAT_R32G32B32A32_SFLOAT;

		void Create();
		// Where the map is this frame, into the frame's constants. Null: no shadows; without smoke that casts one it is not used either
		void Place(const SceneFrameData* data, const glm::vec3& camera, FrameUBO& frame);
		bool IsInUse() const { return m_InUse; }
		VulkanTexture2D* GetMap() const { return m_Map.get(); }
		VkImageView GetView() const { return m_Map->GetView(); }

	private:
		Ref<VulkanTexture2D> m_Map;
		bool m_InUse = false;
	};

}
