#pragma once

/**
 * @file EyePass.h
 * @brief OpenGL eye adaptation: the scene is counted into a histogram (opengl/post/eye_histogram.glsl) that comes back
 * some frames later, without waiting for it, and moves the exposure of its view (EyeAdaptation). As EyeMeter in Vulkan.
 */

#include "EyeAdaptation.h"
#include "PostPassContext.h"
#include "Renderer/Shader.h"
#include "Renderer/UniformBuffer.h"

#include <chrono>
#include <unordered_map>

namespace Lunex {

	class EyePass {
	public:
		void Init();
		void Shutdown();

		// What multiplies the exposure of the settings in the view that ends in the framebuffer `view`, and counts `scene` for the
		// frames to come. 1 when it is off
		float Apply(const PostPassContext& context, uint32_t scene, uint32_t view);

	private:
		static constexpr int kFrames = 3;
		struct Count { uint32_t Buffer = 0; void* Fence = nullptr; };   // Fence: a GLsync, while it has not come back
		struct View {
			EyeAdaptation Eye;
			Count Counts[kFrames];
			int Next = 0;
			std::chrono::steady_clock::time_point Last{};
		};
		static void Release(View& view);

		Ref<Shader> m_Shader;
		Ref<UniformBuffer> m_Params;
		std::unordered_map<uint32_t, View> m_Views;
	};

}
