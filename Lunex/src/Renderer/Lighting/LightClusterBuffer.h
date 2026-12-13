#pragma once

/**
 * @file LightClusterBuffer.h
 * @brief The light clusters of the OpenGL view in a storage buffer (opengl lib/lights.glsl
 * LightClusterData, binding kBinding): the camera they were built with, the grid, then
 * BuildLightClusters' data. Disabled, the shaders go through every light.
 */

#include "Core/Core.h"
#include "Renderer/Lighting/LightClusters.h"

#include <cstdint>
#include <vector>

namespace Lunex {

	class StorageBuffer;

	class LightClusterBuffer {
	public:
		static constexpr uint32_t kBinding = 5;

		// Clusters of `lights` (indexed as the lights storage buffer) for this camera
		void Upload(const std::vector<LightReach>& lights, const glm::mat4& view, const glm::mat4& projection);
		// No clusters (the light list changed, or a view without them): every light everywhere
		void Disable();

	private:
		struct Header {
			glm::mat4 ViewProjection{ 1.0f };
			glm::mat4 View{ 1.0f };
			glm::vec4 Grid{ 0.0f };    // cols, rows, slices, w 1 = in use
			glm::vec4 Depth{ 0.0f };   // near, slices / log(far / near)
		};
		void Write(const Header& header, const std::vector<uint32_t>& data);

		Ref<StorageBuffer> m_Buffer;
		uint32_t m_Capacity = 0;
		std::vector<uint8_t> m_Staging;
	};

}
