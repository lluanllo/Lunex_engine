#pragma once

/**
 * @file StylePass.h
 * @brief The shaders of the user (Renderer/Style) under OpenGL: the light of the deferred and forward passes, and the
 * effects over the image.
 */

#include "PostPassContext.h"
#include "Renderer/Style/StyleFrame.h"

namespace Lunex {

	class Shader;

	namespace StylePass {
		// Those of the scene that is about to be lit, seen from there. Their values and textures stay bound for its lights
		void Begin(Scene* scene, const StyleView& view);

		// The code of its light, null when it is the engine's
		const ShaderCode* Lighting();
		// The deferred lighting with it; `engine` when there is none or it does not build
		const Ref<Shader>& LightingShader(const Ref<Shader>& engine);
		// The same for the water
		const Ref<Shader>& WaterShader(const Ref<Shader>& engine);

		// Effects before tone mapping: from `scene` to the image that is returned (it, when there are none)
		uint32_t BeforeToneMapping(const PostPassContext& context, uint32_t scene);
		// Effects after it, over the image of `target`
		void AfterToneMapping(const PostPassContext& context, const Framebuffer& target);

		void Shutdown();
	}

}
