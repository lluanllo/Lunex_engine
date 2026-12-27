#include "stpch.h"
#include "EyePass.h"

#include "Log/Log.h"

#include <glad/glad.h>

#include <algorithm>

namespace Lunex {

	namespace {
		struct Params { glm::ivec2 Samples; float MinStop, MaxStop; };
		constexpr uint32_t kPixelsPerSample = 4, kGroup = 16, kBinding = 7;
		constexpr GLsizeiptr kSize = EyeAdaptation::kBins * sizeof(uint32_t);
		constexpr size_t kMostViews = 8;   // framebuffers that were resized leave theirs behind
	}

	void EyePass::Init() {
		m_Shader = Shader::CreateCompute("assets/shaders/opengl/post/eye_histogram.glsl");
		if (!m_Shader || !m_Shader->IsValid()) LNX_LOG_ERROR("EyePass: post/eye_histogram.glsl did not compile, the exposure stays fixed");
		m_Params = UniformBuffer::Create(sizeof(Params), 0);
	}

	void EyePass::Release(View& view) {
		for (Count& c : view.Counts) {
			if (c.Fence) glDeleteSync(static_cast<GLsync>(c.Fence));
			if (c.Buffer) glDeleteBuffers(1, &c.Buffer);
			c = {};
		}
	}

	void EyePass::Shutdown() {
		for (auto& [id, view] : m_Views) Release(view);
		m_Views.clear();
		m_Shader.reset();
		m_Params.reset();
	}

	float EyePass::Apply(const PostPassContext& context, uint32_t scene, uint32_t view) {
		const PostProcessConfig& config = *context.Config;
		if (!config.EnableEyeAdaptation || !m_Shader || !m_Shader->IsValid()) {
			if (const auto it = m_Views.find(view); it != m_Views.end()) { Release(it->second); m_Views.erase(it); }
			return 1.0f;
		}
		if (m_Views.size() >= kMostViews && !m_Views.contains(view)) {
			const auto oldest = std::min_element(m_Views.begin(), m_Views.end(), [](const auto& a, const auto& b) { return a.second.Last < b.second.Last; });
			Release(oldest->second);
			m_Views.erase(oldest);
		}
		View& v = m_Views[view];
		const auto now = std::chrono::steady_clock::now();
		// (a frame that took long, such as a load, is not time spent looking)
		const float seconds = std::min(std::chrono::duration<float>(now - v.Last).count(), 0.1f);
		v.Last = now;

		// ---- What came back: the oldest one, if the GPU has finished it ----
		Count& c = v.Counts[v.Next];
		if (c.Fence) {
			const GLenum state = glClientWaitSync(static_cast<GLsync>(c.Fence), 0, 0);
			if (state != GL_ALREADY_SIGNALED && state != GL_CONDITION_SATISFIED) return v.Eye.Exposure();
			glDeleteSync(static_cast<GLsync>(c.Fence));
			c.Fence = nullptr;
			uint32_t bins[EyeAdaptation::kBins];
			glGetNamedBufferSubData(c.Buffer, 0, kSize, bins);
			v.Eye.Step({ config.EyeAmount, config.EyeDarkStops, config.EyeBrightStops, config.EyeSpeedToLight, config.EyeSpeedToDark }, bins, seconds);
		}

		// ---- This frame, for later ----
		if (!c.Buffer) {
			glCreateBuffers(1, &c.Buffer);
			glNamedBufferStorage(c.Buffer, kSize, nullptr, GL_DYNAMIC_STORAGE_BIT);
		}
		const uint32_t zero = 0;
		glClearNamedBufferData(c.Buffer, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);
		const Params params{ { std::max(context.Width / kPixelsPerSample, 1u), std::max(context.Height / kPixelsPerSample, 1u) }, EyeAdaptation::kMinStop, EyeAdaptation::kMaxStop };
		m_Shader->Bind();
		m_Params->SetData(&params, sizeof(Params));
		glBindTextureUnit(0, scene);
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kBinding, c.Buffer);
		glDispatchCompute((params.Samples.x + kGroup - 1) / kGroup, (params.Samples.y + kGroup - 1) / kGroup, 1);
		glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
		c.Fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		v.Next = (v.Next + 1) % kFrames;
		return v.Eye.Exposure();
	}

}
