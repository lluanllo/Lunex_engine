#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Quality.h"

#include <algorithm>

namespace Lunex::VulkanScene::Passes {

	namespace {
		constexpr float kDirectionalType = 0.0f;   // GPULight::DirType.w (LightGatherer)

		// The shadowed sun, else the first directional light
		const GPULight* FindSun(const SceneFrameData& data) {
			if (data.SunIndex >= 0) return &data.Lights[data.SunIndex];
			for (uint32_t i = 0; i < data.PunctualCount && i < data.Lights.size(); i++)
				if (data.Lights[i].DirType.w == kDirectionalType) return &data.Lights[i];
			return nullptr;
		}
	}

	void GodRays(PassContext& pc, const SceneFrameData& data, const glm::mat4& viewProj) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const ScenePipelines& pipes = pc.Pipelines();
		const uint32_t W = pc.Width(), H = pc.Height();
		if (!pc.View.PostProcess || !pp.EnableGodRays || pp.GodRaysIntensity <= 0.0f || !pipes.GodRaysPipe || !pipes.AddFilteredPipe || W < 32 || H < 32) return;
		const GPULight* sun = FindSun(data);
		if (!sun) return;

		// The sun's place on the screen: its direction seen from infinitely far (none behind the
		// camera or in orthographic views); the shafts fade out as it leaves the screen
		const glm::vec4 clip = viewProj * glm::vec4(-glm::normalize(glm::vec3(sun->DirType)), 0.0f);
		if (clip.w <= 1e-4f) return;
		const glm::vec2 sunUV = glm::vec2(clip) / clip.w * 0.5f + 0.5f;
		const float outside = std::max(std::max(-sunUV.x, sunUV.x - 1.0f), std::max(-sunUV.y, sunUV.y - 1.0f));
		const float fade = 1.0f - glm::smoothstep(0.0f, 0.6f, outside);
		if (fade <= 0.0f) return;
		constexpr float kScattered = 0.25f;   // of the sun's light that reaches the camera as shafts at intensity 1
		const glm::vec3 color = glm::vec3(sun->Color) * sun->Color.w * pp.GodRaysIntensity * fade * kScattered;

		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		const uint32_t rw = std::max(1u, W / 2), rh = std::max(1u, H / 2);
		if (!vt.GodRays) vt.GodRays = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(rw, rh, RHI::TextureFormat::RGBA16F));
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

		// March towards the sun (half resolution)
		BeginColorPass(cmd, vt.GodRays.get(), true);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.GodRaysPipe);
		BindPostSet(pc, PostSet(pc, vt.Depth.get(), nullptr));
		PushPost(pc, { glm::vec4(sunUV, std::clamp(pp.GodRaysLength, 0.01f, 1.0f), std::clamp(pp.GodRaysDecay, 0.5f, 1.0f)),
			glm::vec4(color, static_cast<float>(W) / H), {}, glm::ivec4(std::clamp(Quality::Scaled(pp.GodRaysSamples, Quality::Get().EffectSamples), 8, 128), 0, 0, 0) });
		DrawFullscreen(cmd);
		vkCmdEndRendering(cmd);
		vt.GodRays->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

		// Filtered add onto the HDR image
		BeginColorPass(cmd, vt.HDR.get(), false);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.AddFilteredPipe);
		BindPostSet(pc, PostSet(pc, vt.GodRays.get(), nullptr));
		PushPost(pc, { glm::vec4(1.0f / rw, 1.0f / rh, 0.0f, 0.0f), {}, {}, {} });
		DrawFullscreen(cmd);
		vkCmdEndRendering(cmd);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
