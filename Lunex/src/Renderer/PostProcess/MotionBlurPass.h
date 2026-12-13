#pragma once

/**
 * @file MotionBlurPass.h
 * @brief OpenGL motion blur (opengl/post/motion_blur.glsl): the scene smeared along the motion
 * of each pixel while the shutter is open. The camera's motion comes from the view-projection of
 * last frame, the meshes' from PostProcessFrameInputs::Motion (MeshMotionTracker).
 */

#include "PostPassContext.h"
#include "Renderer/Shader.h"
#include "Renderer/UniformBuffer.h"
#include "Renderer/StorageBuffer.h"

namespace Lunex {

	struct MeshMove;

	class MotionBlurPass {
	public:
		void Init();
		void Shutdown();

		// `source` blurred into the pass's own image, which it returns; `source` itself when the
		// blur is off or nothing moved
		uint32_t Apply(const PostPassContext& context, uint32_t source);

	private:
		// The moved entities as an open addressing table (binding 6); returns its size - 1, -1 when empty
		int UploadTable(const std::vector<MeshMove>& moved);

		Ref<Shader> m_Shader;
		Ref<UniformBuffer> m_Params;
		Ref<StorageBuffer> m_Table;
		uint32_t m_TableCapacity = 0;   // entries
		PostTexture m_Target;
	};

}
