#pragma once

/**
 * @file GodRaysPass.h
 * @brief OpenGL light shafts of the sun (opengl/post/god_rays.glsl): marched at half resolution
 * toward the sun's place on the screen through the sky, then filtered and added onto the scene.
 */

#include "PostPassContext.h"
#include "Renderer/Shader.h"
#include "Renderer/UniformBuffer.h"

namespace Lunex {

	class GodRaysPass {
	public:
		void Init();
		void Shutdown();

		// Adds the shafts onto `scene` (a render texture of the scene's size)
		void Apply(const PostPassContext& context, uint32_t scene);

	private:
		Ref<Shader> m_Shader;
		Ref<UniformBuffer> m_Params;
		PostTexture m_Shafts;
	};

}
