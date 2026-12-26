#include "stpch.h"
#include "GodRaysPass.h"

#include "Renderer/Quality.h"
#include "Log/Log.h"

#include <glad/glad.h>

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr float kScattered = 0.25f;   // of the sun's light that reaches the camera as shafts at intensity 1

		struct alignas(16) Params {
			glm::vec4 March;
			glm::vec4 Light;
			glm::vec4 Texel;
			int Mode = 0;
			int Samples = 48;
			int Pad0 = 0, Pad1 = 0;
		};
	}

	void GodRaysPass::Init() {
		m_Shader = Shader::Create("assets/shaders/opengl/post/god_rays.glsl");
		if (!m_Shader || !m_Shader->IsValid()) LNX_LOG_ERROR("GodRaysPass: post/god_rays.glsl did not compile");
		m_Params = UniformBuffer::Create(sizeof(Params), 0);
	}

	void GodRaysPass::Shutdown() {
		m_Shafts.Release();
		m_Shader.reset();
		m_Params.reset();
	}

	void GodRaysPass::Apply(const PostPassContext& context, uint32_t scene) {
		const PostProcessConfig& config = *context.Config;
		const PostProcessFrameInputs& in = *context.Inputs;
		const uint32_t W = context.Width, H = context.Height;
		if (!config.EnableGodRays || config.GodRaysIntensity <= 0.0f || !in.Sun.Present || !in.DepthTex || W < 32 || H < 32) return;
		if (!m_Shader || !m_Shader->IsValid()) return;

		// The sun's place on the screen: its direction seen from infinitely far (none behind the
		// camera or in orthographic views); the shafts fade out as it leaves the screen
		const glm::vec4 clip = in.Projection * in.View * glm::vec4(-glm::normalize(in.Sun.Direction), 0.0f);
		if (clip.w <= 1e-4f) return;
		const glm::vec2 sunUV = glm::vec2(clip) / clip.w * 0.5f + 0.5f;
		const float outside = std::max(std::max(-sunUV.x, sunUV.x - 1.0f), std::max(-sunUV.y, sunUV.y - 1.0f));
		const float fade = 1.0f - glm::smoothstep(0.0f, 0.6f, outside);
		if (fade <= 0.0f) return;

		const uint32_t w = std::max(1u, W / 2), h = std::max(1u, H / 2);
		m_Shafts.Ensure(GL_RGBA16F, w, h);

		Params params;
		params.March = glm::vec4(sunUV, std::clamp(config.GodRaysLength, 0.01f, 1.0f), std::clamp(config.GodRaysDecay, 0.5f, 1.0f));
		params.Light = glm::vec4(in.Sun.Radiance * config.GodRaysIntensity * fade * kScattered, static_cast<float>(W) / H);
		params.Texel = glm::vec4(1.0f / w, 1.0f / h, 0.0f, 0.0f);
		params.Samples = std::clamp(Quality::Scaled(config.GodRaysSamples, Quality::Get().EffectSamples), 8, 128);

		glBindFramebuffer(GL_FRAMEBUFFER, context.Framebuffer);
		glNamedFramebufferDrawBuffer(context.Framebuffer, GL_COLOR_ATTACHMENT0);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_BLEND);
		m_Shader->Bind();

		// March toward the sun (half resolution)
		params.Mode = 0;
		m_Params->SetData(&params, sizeof(Params));
		glNamedFramebufferTexture(context.Framebuffer, GL_COLOR_ATTACHMENT0, m_Shafts.Id, 0);
		glViewport(0, 0, w, h);
		glBindTextureUnit(0, in.DepthTex);
		context.DrawFullscreen();

		// Filtered add onto the scene (its alpha, the bloom mask, stays)
		params.Mode = 1;
		m_Params->SetData(&params, sizeof(Params));
		glNamedFramebufferTexture(context.Framebuffer, GL_COLOR_ATTACHMENT0, scene, 0);
		glViewport(0, 0, W, H);
		glBindTextureUnit(0, m_Shafts.Id);
		glEnable(GL_BLEND);
		glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
		context.DrawFullscreen();
		glDisable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	}

}
