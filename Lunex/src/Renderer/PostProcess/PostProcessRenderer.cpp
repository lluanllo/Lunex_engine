#include "stpch.h"
#include "PostProcessRenderer.h"
#include "ColorGrade.h"
#include "StylePass.h"
#include "PostPassContext.h"
#include "MotionBlurPass.h"
#include "GodRaysPass.h"
#include "EyePass.h"

#include "RHI/RHI.h"
#include "Renderer/Quality.h"
#include "Renderer/UniformBuffer.h"
#include "Log/Log.h"

#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>

namespace Lunex {

	// ============================================================================
	// INTERNAL DATA
	// ============================================================================

	struct BloomMip {
		glm::ivec2 Size = { 0, 0 };
		uint32_t TexID = 0;   // GL texture
	};

	// UBO data matching shader layout(std140, binding = 0) uniform BloomDownParams
	struct BloomDownParamsUBO {
		glm::vec2 SrcResolution;
		float Threshold;
		int ApplyThreshold;
	};

	// UBO data matching shader layout(std140, binding = 0) uniform BloomUpParams
	struct BloomUpParamsUBO {
		float FilterRadius;
		float _pad1;
		float _pad2;
		float _pad3;
	};

	// UBO data matching shader layout(std140, binding = 0) uniform CompositeParams
	struct CompositeParamsUBO {
		int   EnableBloom;
		float BloomIntensity;
		int   EnableVignette;
		float VignetteIntensity;
		float VignetteRoundness;
		float VignetteSmoothness;
		int   EnableChromaticAberration;
		float ChromaticAberrationIntensity;
		int   ToneMapOperator;
		float Exposure;
		float Gamma;
		int   EnableSSR;
		float FlareIntensity;
		float _pad[3];
		ColorGrade Grade;
	};

	// UBO data matching shader layout(std140, binding = 0) uniform SSRParams
	struct SSRParamsUBO {
		glm::mat4 View;
		glm::mat4 Projection;
		float MaxDistance;
		float Thickness;
		int   MaxSteps;
		float MaxRoughness;
		float Intensity;
		float EdgeFade;
		float _pad0;
		float _pad1;
	};

	// UBO data matching opengl/post/ssgi.glsl
	struct SSGIParamsUBO {
		glm::mat4 View;
		glm::mat4 Projection;
		glm::mat4 PrevViewProj;
		glm::vec4 Params;
		glm::vec4 Texel;
		int Mode;
		int Rays;
		int HistoryValid;
		int _pad;
	};

	struct FlareParamsUBO {
		glm::vec4 Flare;
		glm::vec4 Screen;
	};

	struct PostProcessData {
		bool Initialized = false;

		PostProcessConfig Config;   // of the project
		PostProcessConfig Look;     // of the view that is being drawn

		// ========== SHADERS ==========
		Ref<Shader> BloomDownsampleShader;
		Ref<Shader> BloomUpsampleShader;
		Ref<Shader> CompositeShader;
		Ref<Shader> SSRShader;
		Ref<Shader> SSGIShader;
		Ref<Shader> FlareShader;

		// ========== UNIFORM BUFFERS ==========
		Ref<UniformBuffer> BloomDownUBO;
		Ref<UniformBuffer> BloomUpUBO;
		Ref<UniformBuffer> CompositeUBO;
		Ref<UniformBuffer> SSRUBO;
		Ref<UniformBuffer> SSGIUBO;
		Ref<UniformBuffer> FlareUBO;

		// ========== PASSES WITH THEIR OWN FILES ==========
		GodRaysPass GodRays;
		MotionBlurPass MotionBlur;
		EyePass Eye;

		// ========== FRAME RESOURCES ==========
		// Copy of the scene color: effects read from here while writing the real target
		// (reading and writing the same texture in one pass is undefined behavior).
		uint32_t SceneCopyTex = 0;
		uint32_t SceneCopyFormat = 0;
		uint32_t SSRTex = 0;
		uint32_t GITex[4] = {};          // trace, history x2, filter (half resolution)
		uint32_t GIWidth = 0, GIHeight = 0;
		bool GIHistoryValid = false;
		uint32_t GIFrame = 0;
		glm::mat4 GIPrevViewProj = glm::mat4(1.0f);
		uint32_t FlareTex = 0, FlareWidth = 0, FlareHeight = 0;
		uint32_t FrameWidth = 0;
		uint32_t FrameHeight = 0;
		PostProcessFrameInputs Inputs;

		// ========== FULL-SCREEN QUAD ==========
		Ref<VertexArray>  QuadVAO;
		Ref<VertexBuffer> QuadVBO;

		// ========== BLOOM RESOURCES ==========
		std::vector<BloomMip> BloomMips;
		uint32_t BloomFBO = 0;

		uint32_t CurrentWidth  = 0;
		uint32_t CurrentHeight = 0;
	};

	static PostProcessData s_Data;

	// ============================================================================
	// HELPERS
	// ============================================================================

	static void DrawFullScreenQuad() {
		s_Data.QuadVAO->Bind();
		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->DrawArrays(6);
		}
	}

	// ============================================================================
	// INIT / SHUTDOWN
	// ============================================================================

	void PostProcessRenderer::Init() {
		LNX_PROFILE_FUNCTION();

		// Load shaders
		s_Data.BloomDownsampleShader = Shader::Create("assets/shaders/opengl/post/bloom_down.glsl");
		s_Data.BloomUpsampleShader   = Shader::Create("assets/shaders/opengl/post/bloom_up.glsl");
		s_Data.CompositeShader       = Shader::Create("assets/shaders/opengl/post/composite.glsl");
		s_Data.SSRShader             = Shader::Create("assets/shaders/opengl/post/ssr.glsl");
		if (!s_Data.SSRShader || !s_Data.SSRShader->IsValid())
			LNX_LOG_ERROR("PostProcessRenderer: Failed to compile post/ssr.glsl!");

		if (!s_Data.BloomDownsampleShader || !s_Data.BloomDownsampleShader->IsValid())
			LNX_LOG_ERROR("PostProcessRenderer: Failed to compile post/bloom_down.glsl!");
		if (!s_Data.BloomUpsampleShader || !s_Data.BloomUpsampleShader->IsValid())
			LNX_LOG_ERROR("PostProcessRenderer: Failed to compile post/bloom_up.glsl!");
		if (!s_Data.CompositeShader || !s_Data.CompositeShader->IsValid())
			LNX_LOG_ERROR("PostProcessRenderer: Failed to compile post/composite.glsl!");

		s_Data.SSGIShader = Shader::Create("assets/shaders/opengl/post/ssgi.glsl");
		s_Data.FlareShader = Shader::Create("assets/shaders/opengl/post/lens_flare.glsl");
		if (!s_Data.SSGIShader || !s_Data.SSGIShader->IsValid())
			LNX_LOG_ERROR("PostProcessRenderer: Failed to compile post/ssgi.glsl!");
		if (!s_Data.FlareShader || !s_Data.FlareShader->IsValid())
			LNX_LOG_ERROR("PostProcessRenderer: Failed to compile post/lens_flare.glsl!");

		// Create UBOs (binding 0 for each shader - they are separate programs)
		s_Data.BloomDownUBO = UniformBuffer::Create(sizeof(BloomDownParamsUBO), 0);
		s_Data.BloomUpUBO   = UniformBuffer::Create(sizeof(BloomUpParamsUBO), 0);
		s_Data.CompositeUBO = UniformBuffer::Create(sizeof(CompositeParamsUBO), 0);
		s_Data.SSRUBO       = UniformBuffer::Create(sizeof(SSRParamsUBO), 0);
		s_Data.SSGIUBO      = UniformBuffer::Create(sizeof(SSGIParamsUBO), 0);
		s_Data.FlareUBO     = UniformBuffer::Create(sizeof(FlareParamsUBO), 0);

		// Create full-screen quad (same as DeferredRenderer)
		float quadVertices[] = {
			// positions        // texcoords
			-1.0f,  1.0f, 0.0f,  0.0f, 1.0f,
			-1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
			 1.0f, -1.0f, 0.0f,  1.0f, 0.0f,

			-1.0f,  1.0f, 0.0f,  0.0f, 1.0f,
			 1.0f, -1.0f, 0.0f,  1.0f, 0.0f,
			 1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
		};

		s_Data.QuadVAO = VertexArray::Create();
		s_Data.QuadVBO = VertexBuffer::Create(quadVertices, sizeof(quadVertices));
		s_Data.QuadVBO->SetLayout({
			{ ShaderDataType::Float3, "a_Position" },
			{ ShaderDataType::Float2, "a_TexCoords" }
		});
		s_Data.QuadVAO->AddVertexBuffer(s_Data.QuadVBO);

		// Create bloom FBO (we attach different textures per pass)
		glCreateFramebuffers(1, &s_Data.BloomFBO);

		s_Data.GodRays.Init();
		s_Data.MotionBlur.Init();
		s_Data.Eye.Init();

		s_Data.Initialized = true;
		LNX_LOG_INFO("PostProcessRenderer initialized");
	}

	void PostProcessRenderer::Shutdown() {
		LNX_PROFILE_FUNCTION();

		StylePass::Shutdown();

		// Destroy bloom mip textures
		for (auto& mip : s_Data.BloomMips) {
			if (mip.TexID) {
				glDeleteTextures(1, &mip.TexID);
				mip.TexID = 0;
			}
		}
		s_Data.BloomMips.clear();

		if (s_Data.BloomFBO) {
			glDeleteFramebuffers(1, &s_Data.BloomFBO);
			s_Data.BloomFBO = 0;
		}

		if (s_Data.SceneCopyTex) { glDeleteTextures(1, &s_Data.SceneCopyTex); s_Data.SceneCopyTex = 0; }
		if (s_Data.SSRTex)       { glDeleteTextures(1, &s_Data.SSRTex);       s_Data.SSRTex = 0; }
		for (auto& tex : s_Data.GITex) if (tex) { glDeleteTextures(1, &tex); tex = 0; }
		if (s_Data.FlareTex)     { glDeleteTextures(1, &s_Data.FlareTex);     s_Data.FlareTex = 0; }
		s_Data.GodRays.Shutdown();
		s_Data.MotionBlur.Shutdown();
		s_Data.Eye.Shutdown();

		s_Data.Initialized = false;
		LNX_LOG_INFO("PostProcessRenderer shutdown");
	}

	bool PostProcessRenderer::IsInitialized() {
		return s_Data.Initialized;
	}

	PostProcessConfig& PostProcessRenderer::GetConfig() {
		return s_Data.Config;
	}

	const PostProcessConfig& PostProcessRenderer::ForView() { return s_Data.Look; }
	void PostProcessRenderer::SetView(const PostProcessConfig& look) { s_Data.Look = look; }

	// ============================================================================
	// BLOOM RESOURCE CREATION
	// ============================================================================

	void PostProcessRenderer::CreateBloomResources(uint32_t width, uint32_t height) {
		// Destroy old mips
		for (auto& mip : s_Data.BloomMips) {
			if (mip.TexID) glDeleteTextures(1, &mip.TexID);
		}
		s_Data.BloomMips.clear();

		int levels = std::clamp(s_Data.Look.BloomMipLevels, 1, 8);
		glm::ivec2 mipSize = { width / 2, height / 2 };

		for (int i = 0; i < levels; i++) {
			BloomMip mip;
			mip.Size = { std::max(mipSize.x, 1), std::max(mipSize.y, 1) };

			glCreateTextures(GL_TEXTURE_2D, 1, &mip.TexID);
			glTextureStorage2D(mip.TexID, 1, GL_R11F_G11F_B10F, mip.Size.x, mip.Size.y);
			glTextureParameteri(mip.TexID, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTextureParameteri(mip.TexID, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTextureParameteri(mip.TexID, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTextureParameteri(mip.TexID, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			s_Data.BloomMips.push_back(mip);
			mipSize /= 2;
		}

		s_Data.CurrentWidth  = width;
		s_Data.CurrentHeight = height;
	}

	// ============================================================================
	// FRAME RESOURCES (scene copy + SSR target)
	// ============================================================================

	void PostProcessRenderer::CreateFrameResources(uint32_t width, uint32_t height, uint32_t sceneFormat) {
		if (s_Data.SceneCopyTex) glDeleteTextures(1, &s_Data.SceneCopyTex);
		if (s_Data.SSRTex)       glDeleteTextures(1, &s_Data.SSRTex);

		auto makeTex = [](uint32_t& id, GLenum format, uint32_t w, uint32_t h) {
			glCreateTextures(GL_TEXTURE_2D, 1, &id);
			glTextureStorage2D(id, 1, format, w, h);
			glTextureParameteri(id, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTextureParameteri(id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTextureParameteri(id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTextureParameteri(id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		};

		makeTex(s_Data.SceneCopyTex, sceneFormat, width, height);
		makeTex(s_Data.SSRTex, GL_RGBA16F, width, height);

		s_Data.SceneCopyFormat = sceneFormat;
		s_Data.FrameWidth = width;
		s_Data.FrameHeight = height;
	}

	void PostProcessRenderer::SetFrameInputs(const PostProcessFrameInputs& inputs) {
		s_Data.Inputs = inputs;
	}

	// ============================================================================
	// SSR PASS
	// ============================================================================

	void PostProcessRenderer::ExecuteSSR(uint32_t width, uint32_t height) {
		const auto& in = s_Data.Inputs;
		if (!s_Data.SSRShader || !s_Data.SSRShader->IsValid()) return;
		if (!in.NormalRoughnessTex || !in.PositionSpecularTex || !in.DepthTex || !in.AlbedoMetallicTex) return;

		glBindFramebuffer(GL_FRAMEBUFFER, s_Data.BloomFBO);
		glNamedFramebufferTexture(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0, s_Data.SSRTex, 0);
		glNamedFramebufferDrawBuffer(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0);
		glViewport(0, 0, width, height);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_BLEND);

		s_Data.SSRShader->Bind();

		SSRParamsUBO params;
		params.View = in.View;
		params.Projection = in.Projection;
		params.MaxDistance = std::max(s_Data.Look.SSRMaxDistance, 0.1f);
		params.Thickness = std::max(s_Data.Look.SSRThickness, 0.001f);
		params.MaxSteps = std::clamp(Quality::Scaled(s_Data.Look.SSRMaxSteps, Quality::Get().EffectSamples), 8, 256);
		params.MaxRoughness = std::clamp(s_Data.Look.SSRMaxRoughness, 0.05f, 1.0f);
		params.Intensity = s_Data.Look.SSRIntensity;
		params.EdgeFade = 0.1f;
		params._pad0 = params._pad1 = 0.0f;
		s_Data.SSRUBO->SetData(&params, sizeof(SSRParamsUBO));

		glBindTextureUnit(0, s_Data.SceneCopyTex);
		glBindTextureUnit(1, in.NormalRoughnessTex);
		glBindTextureUnit(2, in.AlbedoMetallicTex);
		glBindTextureUnit(3, in.PositionSpecularTex);
		glBindTextureUnit(4, in.DepthTex);

		DrawFullScreenQuad();
	}

	// ============================================================================
	// SSGI
	// ============================================================================

	void PostProcessRenderer::ExecuteSSGI(uint32_t width, uint32_t height) {
		const auto& in = s_Data.Inputs;
		if (!s_Data.SSGIShader || !s_Data.SSGIShader->IsValid()) return;
		if (!in.NormalRoughnessTex || !in.PositionSpecularTex || !in.DepthTex || !in.AlbedoMetallicTex) return;
		const uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
		if (w != s_Data.GIWidth || h != s_Data.GIHeight || !s_Data.GITex[0]) {
			for (auto& tex : s_Data.GITex) {
				if (tex) glDeleteTextures(1, &tex);
				glCreateTextures(GL_TEXTURE_2D, 1, &tex);
				glTextureStorage2D(tex, 1, GL_RGBA16F, w, h);
				glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			}
			s_Data.GIWidth = w;
			s_Data.GIHeight = h;
			s_Data.GIHistoryValid = false;
		}

		glBindFramebuffer(GL_FRAMEBUFFER, s_Data.BloomFBO);
		glNamedFramebufferDrawBuffer(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_BLEND);
		s_Data.SSGIShader->Bind();
		glBindTextureUnit(1, in.NormalRoughnessTex);
		glBindTextureUnit(2, in.AlbedoMetallicTex);
		glBindTextureUnit(3, in.PositionSpecularTex);
		glBindTextureUnit(4, in.DepthTex);

		SSGIParamsUBO params{};
		params.View = in.View;
		params.Projection = in.Projection;
		params.PrevViewProj = s_Data.GIPrevViewProj;
		params.Params = glm::vec4(std::max(s_Data.Look.SSGIRadius, 0.1f), s_Data.Look.SSGIIntensity, static_cast<float>(s_Data.GIFrame++ & 1023), 1.0f);
		params.Texel = glm::vec4(1.0f / w, 1.0f / h, 0.0f, 0.0f);
		params.Rays = std::clamp(Quality::Scaled(s_Data.Look.SSGIRays, Quality::Get().EffectSamples), 1, 8);
		params.HistoryValid = s_Data.GIHistoryValid ? 1 : 0;
		auto pass = [&](int mode, uint32_t target, uint32_t source, uint32_t tw, uint32_t th, float step) {
			params.Mode = mode;
			params.Params.w = step;
			s_Data.SSGIUBO->SetData(&params, sizeof(params));
			glNamedFramebufferTexture(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0, target, 0);
			glViewport(0, 0, tw, th);
			glBindTextureUnit(0, source);
			DrawFullScreenQuad();
		};
		pass(0, s_Data.GITex[0], s_Data.SceneCopyTex, w, h, 1.0f);
		glBindTextureUnit(5, s_Data.GITex[1]);
		pass(1, s_Data.GITex[2], s_Data.GITex[0], w, h, 1.0f);
		std::swap(s_Data.GITex[1], s_Data.GITex[2]);   // [1] = newest history
		pass(2, s_Data.GITex[0], s_Data.GITex[1], w, h, 1.0f);
		pass(2, s_Data.GITex[3], s_Data.GITex[0], w, h, 2.0f);
		pass(2, s_Data.GITex[0], s_Data.GITex[3], w, h, 4.0f);
		// Added onto the scene copy every later effect reads (its alpha, the bloom mask, stays)
		glEnable(GL_BLEND);
		glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
		pass(3, s_Data.SceneCopyTex, s_Data.GITex[0], width, height, 1.0f);
		glDisable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		s_Data.GIHistoryValid = true;
		s_Data.GIPrevViewProj = in.Projection * in.View;
	}

	// ============================================================================
	// LENS FLARE
	// ============================================================================

	void PostProcessRenderer::ExecuteLensFlare(uint32_t width, uint32_t height) {
		if (!s_Data.FlareShader || !s_Data.FlareShader->IsValid() || s_Data.BloomMips.empty()) return;
		const uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
		if (w != s_Data.FlareWidth || h != s_Data.FlareHeight || !s_Data.FlareTex) {
			if (s_Data.FlareTex) glDeleteTextures(1, &s_Data.FlareTex);
			glCreateTextures(GL_TEXTURE_2D, 1, &s_Data.FlareTex);
			glTextureStorage2D(s_Data.FlareTex, 1, GL_R11F_G11F_B10F, w, h);
			glTextureParameteri(s_Data.FlareTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTextureParameteri(s_Data.FlareTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTextureParameteri(s_Data.FlareTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTextureParameteri(s_Data.FlareTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			s_Data.FlareWidth = w;
			s_Data.FlareHeight = h;
		}
		s_Data.FlareShader->Bind();
		FlareParamsUBO params;
		params.Flare = glm::vec4(static_cast<float>(std::clamp(s_Data.Look.LensFlareGhosts, 0, 12)), s_Data.Look.LensFlareHalo,
			s_Data.Look.LensFlareDistortion, s_Data.Look.LensFlareStreaks);
		params.Screen = glm::vec4(static_cast<float>(width) / static_cast<float>(std::max(height, 1u)), 0.0f, 0.0f, 0.0f);
		s_Data.FlareUBO->SetData(&params, sizeof(params));
		glNamedFramebufferTexture(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0, s_Data.FlareTex, 0);
		glViewport(0, 0, w, h);
		glBindTextureUnit(0, s_Data.BloomMips[std::min<size_t>(4, s_Data.BloomMips.size() - 1)].TexID);
		DrawFullScreenQuad();
	}

	// ============================================================================
	// VIEWPORT RESIZE
	// ============================================================================

	void PostProcessRenderer::OnViewportResize(uint32_t width, uint32_t height) {
		if (!s_Data.Initialized) return;
		if (width == s_Data.CurrentWidth && height == s_Data.CurrentHeight) return;
		CreateBloomResources(width, height);
	}

	// ============================================================================
	// BLOOM PASS
	// ============================================================================

	void PostProcessRenderer::ExecuteBloom(uint32_t sceneColorTexID, uint32_t width, uint32_t height) {
		if (!s_Data.BloomDownsampleShader || !s_Data.BloomDownsampleShader->IsValid()) return;
		if (!s_Data.BloomUpsampleShader   || !s_Data.BloomUpsampleShader->IsValid()) return;
		if (s_Data.BloomMips.empty()) return;

		glBindFramebuffer(GL_FRAMEBUFFER, s_Data.BloomFBO);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_BLEND);

		// ===== DOWNSAMPLE PASS (with threshold on first iteration) =====
		s_Data.BloomDownsampleShader->Bind();

		uint32_t srcTexture = sceneColorTexID;

		for (size_t i = 0; i < s_Data.BloomMips.size(); i++) {
			const auto& mip = s_Data.BloomMips[i];

			glNamedFramebufferTexture(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0, mip.TexID, 0);
			glViewport(0, 0, mip.Size.x, mip.Size.y);

			// Upload UBO data per iteration
			BloomDownParamsUBO downParams;
			downParams.SrcResolution = i == 0
				? glm::vec2((float)width, (float)height)
				: glm::vec2((float)s_Data.BloomMips[i - 1].Size.x,
							(float)s_Data.BloomMips[i - 1].Size.y);
			downParams.Threshold = s_Data.Look.BloomThreshold;
			downParams.ApplyThreshold = (i == 0) ? (s_Data.Look.BloomSource == 1 ? 2 : 1) : 0;
			s_Data.BloomDownUBO->SetData(&downParams, sizeof(BloomDownParamsUBO));

			glBindTextureUnit(0, srcTexture);
			DrawFullScreenQuad();

			srcTexture = mip.TexID;
		}

		// Lens flare: from the downsampled lights, before the upsample spreads them
		if (s_Data.Look.EnableLensFlare && s_Data.Look.LensFlareIntensity > 0.0f)
			ExecuteLensFlare(width, height);

		// ===== UPSAMPLE PASS (additive) =====
		s_Data.BloomUpsampleShader->Bind();

		BloomUpParamsUBO upParams;
		upParams.FilterRadius = s_Data.Look.BloomRadius;
		upParams._pad1 = 0.0f;
		upParams._pad2 = 0.0f;
		upParams._pad3 = 0.0f;
		s_Data.BloomUpUBO->SetData(&upParams, sizeof(BloomUpParamsUBO));

		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE);  // Additive blending

		for (int i = (int)s_Data.BloomMips.size() - 1; i > 0; i--) {
			const auto& srcMip = s_Data.BloomMips[i];
			const auto& dstMip = s_Data.BloomMips[i - 1];

			glNamedFramebufferTexture(s_Data.BloomFBO, GL_COLOR_ATTACHMENT0, dstMip.TexID, 0);
			glViewport(0, 0, dstMip.Size.x, dstMip.Size.y);

			glBindTextureUnit(0, srcMip.TexID);
			DrawFullScreenQuad();
		}

		glDisable(GL_BLEND);
	}

	// ============================================================================
	// EXECUTE ALL POST-PROCESSING
	// ============================================================================

	void PostProcessRenderer::Execute(uint32_t sceneColorTexID, const Ref<Framebuffer>& targetFramebuffer,
									  uint32_t width, uint32_t height) {
		LNX_PROFILE_FUNCTION();

		if (!s_Data.Initialized || width == 0 || height == 0) return;

		// ===== COPY SCENE COLOR =====
		// Everything below samples the copy; the composite then writes the real target.
		GLint sceneFormat = GL_RGBA16F;
		glGetTextureLevelParameteriv(sceneColorTexID, 0, GL_TEXTURE_INTERNAL_FORMAT, &sceneFormat);
		if (width != s_Data.FrameWidth || height != s_Data.FrameHeight ||
			static_cast<uint32_t>(sceneFormat) != s_Data.SceneCopyFormat || !s_Data.SceneCopyTex) {
			CreateFrameResources(width, height, static_cast<uint32_t>(sceneFormat));
		}
		glCopyImageSubData(sceneColorTexID, GL_TEXTURE_2D, 0, 0, 0, 0,
						   s_Data.SceneCopyTex, GL_TEXTURE_2D, 0, 0, 0, 0,
						   width, height, 1);
		PostPassContext context;
		context.Framebuffer = s_Data.BloomFBO;
		context.Width = width;
		context.Height = height;
		context.ColorFormat = s_Data.SceneCopyFormat;
		context.Config = &s_Data.Look;
		context.Inputs = &s_Data.Inputs;
		context.DrawFullscreen = DrawFullScreenQuad;

		// ===== GLOBAL ILLUMINATION =====
		if (s_Data.Look.EnableSSGI) ExecuteSSGI(width, height);
		else s_Data.GIHistoryValid = false;

		// ===== LIGHT SHAFTS =====
		s_Data.GodRays.Apply(context, s_Data.SceneCopyTex);

		// ===== SSR =====
		const bool hasSSR = s_Data.Look.EnableSSR;
		if (hasSSR) {
			ExecuteSSR(width, height);
		}

		// ===== MOTION BLUR ===== (bloom and the composite read its image)
		uint32_t sourceTex = s_Data.MotionBlur.Apply(context, s_Data.SceneCopyTex);
		sourceTex = StylePass::BeforeToneMapping(context, sourceTex);

		// ===== EYE ADAPTATION =====
		const float eye = s_Data.Eye.Apply(context, sourceTex, targetFramebuffer->GetRendererID());

		// Ensure bloom resources match viewport size
		const bool hasFlare = s_Data.Look.EnableLensFlare && s_Data.Look.LensFlareIntensity > 0.0f;
		if (s_Data.Look.EnableBloom || hasFlare) {
			if (width != s_Data.CurrentWidth || height != s_Data.CurrentHeight ||
				s_Data.BloomMips.empty()) {
				CreateBloomResources(width, height);
			}
			ExecuteBloom(sourceTex, width, height);
		}

		// ===== COMPOSITE PASS =====
		if (!s_Data.CompositeShader || !s_Data.CompositeShader->IsValid()) return;

		targetFramebuffer->Bind();

		// Restore viewport to full resolution after bloom mip passes
		glViewport(0, 0, width, height);

		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->SetDrawBuffers({ 0 });
			cmdList->SetDepthTestEnabled(false);
			cmdList->SetDepthMask(false);
		}
		glDisable(GL_BLEND);

		s_Data.CompositeShader->Bind();

		// Bind textures (the copy is CLAMP_TO_EDGE, avoiding edge artifacts with chromatic aberration)
		glBindTextureUnit(0, sourceTex);
		if (hasSSR) {
			glBindTextureUnit(2, s_Data.SSRTex);
		}

		bool hasBloom = s_Data.Look.EnableBloom && !s_Data.BloomMips.empty();
		if (hasBloom) {
			glBindTextureUnit(1, s_Data.BloomMips[0].TexID);
		}

		const bool flareReady = hasFlare && s_Data.FlareTex != 0;
		if (flareReady) glBindTextureUnit(3, s_Data.FlareTex);

		// Upload composite UBO
		CompositeParamsUBO compositeParams;
		compositeParams.FlareIntensity = flareReady ? s_Data.Look.LensFlareIntensity : 0.0f;
		compositeParams._pad[0] = compositeParams._pad[1] = compositeParams._pad[2] = 0.0f;
		compositeParams.EnableBloom = hasBloom ? 1 : 0;
		compositeParams.BloomIntensity = s_Data.Look.BloomIntensity;
		compositeParams.EnableVignette = s_Data.Look.EnableVignette ? 1 : 0;
		compositeParams.VignetteIntensity = s_Data.Look.VignetteIntensity;
		compositeParams.VignetteRoundness = s_Data.Look.VignetteRoundness;
		compositeParams.VignetteSmoothness = s_Data.Look.VignetteSmoothness;
		compositeParams.EnableChromaticAberration = s_Data.Look.EnableChromaticAberration ? 1 : 0;
		compositeParams.ChromaticAberrationIntensity = s_Data.Look.ChromaticAberrationIntensity;
		compositeParams.ToneMapOperator = s_Data.Look.ToneMapOperator;
		compositeParams.Exposure = s_Data.Look.Exposure * eye;
		compositeParams.Gamma = s_Data.Look.Gamma;
		compositeParams.EnableSSR = hasSSR ? 1 : 0;
		compositeParams.Grade = ColorGrade::Of(s_Data.Look);
		s_Data.CompositeUBO->SetData(&compositeParams, sizeof(CompositeParamsUBO));

		DrawFullScreenQuad();
		StylePass::AfterToneMapping(context, *targetFramebuffer);

		// Restore state
		if (cmdList) {
			cmdList->SetDepthTestEnabled(true);
			cmdList->SetDepthMask(true);
			cmdList->SetDrawBuffers({ 0, 1 });
		}
	}

} // namespace Lunex
