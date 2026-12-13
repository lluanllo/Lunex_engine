#pragma once

/**
 * @file PostPassContext.h
 * @brief What the OpenGL post-processing passes of PostProcessRenderer share every frame, and
 * the render textures they keep between frames.
 */

#include "PostProcessRenderer.h"

#include <cstdint>

namespace Lunex {

	struct PostPassContext {
		uint32_t Framebuffer = 0;        // scratch framebuffer: each pass attaches its own target
		uint32_t Width = 0, Height = 0;  // of the scene image
		uint32_t ColorFormat = 0;        // GL internal format of the scene image
		const PostProcessConfig* Config = nullptr;
		const PostProcessFrameInputs* Inputs = nullptr;
		void (*DrawFullscreen)() = nullptr;
	};

	// A render texture of a pass (linear filtering, clamped to the edge)
	struct PostTexture {
		uint32_t Id = 0, Width = 0, Height = 0, Format = 0;

		// Made again when the size or format changes
		void Ensure(uint32_t format, uint32_t width, uint32_t height);
		void Release();
	};

}
