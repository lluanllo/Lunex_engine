#pragma once

/**
 * @file RenderOptions.h
 * @brief Render options kept in the project settings (section "Rendering") that are not owned by
 * one renderer. Frustum culling lives in DeferredRenderer, post effects in PostProcessRenderer.
 */

namespace Lunex {

	struct RenderOptions {
		// OpenGL: mesh world transforms computed on the job workers (scenes with 64+ meshes)
		bool ParallelDrawCollection = true;

		static RenderOptions& Get() {
			static RenderOptions s_Options;
			return s_Options;
		}
	};

}
