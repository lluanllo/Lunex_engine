#include "stpch.h"
#include "MotionBlurPass.h"

#include "Renderer/Motion/MeshMotionTracker.h"
#include "Renderer/Quality.h"
#include "Log/Log.h"

#include <glad/glad.h>

#include <algorithm>
#include <climits>

namespace Lunex {

	namespace {
		constexpr uint32_t kTableBinding = 6;     // MotionTable of motion_blur.glsl
		constexpr int kEmpty = INT_MIN;           // free slot (no entity has this ID)
		constexpr float kLongestBlur = 0.06f;     // of the screen: a camera cut does not smear the whole frame

		struct alignas(16) Params {
			glm::mat4 PrevViewProj;
			glm::mat4 Reproject;
			glm::vec4 Blur;
			int Samples = 12;
			int TableMask = -1;
			int Pad0 = 0, Pad1 = 0;
		};

		struct TableEntry {
			glm::ivec4 Key{ kEmpty, 0, 0, 0 };
			glm::mat4 PreviousFromCurrent{ 1.0f };
		};
		static_assert(sizeof(TableEntry) == 80, "std430 layout of MotionEntry");

		// Same hash as Slot() of motion_blur.glsl
		uint32_t Slot(int entity, uint32_t mask) { return ((static_cast<uint32_t>(entity) * 2654435761u) >> 8u) & mask; }
	}

	void MotionBlurPass::Init() {
		m_Shader = Shader::Create("assets/shaders/opengl/post/motion_blur.glsl");
		if (!m_Shader || !m_Shader->IsValid()) LNX_LOG_ERROR("MotionBlurPass: post/motion_blur.glsl did not compile");
		m_Params = UniformBuffer::Create(sizeof(Params), 0);
	}

	void MotionBlurPass::Shutdown() {
		m_Target.Release();
		m_Shader.reset();
		m_Params.reset();
		m_Table.reset();
		m_TableCapacity = 0;
	}

	int MotionBlurPass::UploadTable(const std::vector<MeshMove>& moved) {
		if (moved.empty()) return -1;
		uint32_t size = 16;
		while (size < moved.size() * 2) size *= 2;   // at most half full: short probes
		std::vector<TableEntry> table(size);
		const uint32_t mask = size - 1;
		for (const MeshMove& move : moved) {
			uint32_t slot = Slot(move.Entity, mask);
			while (table[slot].Key.x != kEmpty) slot = (slot + 1) & mask;
			table[slot].Key.x = move.Entity;
			table[slot].PreviousFromCurrent = move.PreviousFromCurrent;
		}
		if (size > m_TableCapacity) {
			m_Table = StorageBuffer::Create(static_cast<uint32_t>(size * sizeof(TableEntry)), kTableBinding);
			m_TableCapacity = size;
		}
		m_Table->SetData(table.data(), static_cast<uint32_t>(table.size() * sizeof(TableEntry)));
		m_Table->BindForRead(kTableBinding);
		return static_cast<int>(mask);
	}

	uint32_t MotionBlurPass::Apply(const PostPassContext& context, uint32_t source) {
		const PostProcessConfig& config = *context.Config;
		const PostProcessFrameInputs& in = *context.Inputs;
		if (!config.EnableMotionBlur || config.MotionBlurShutter <= 0.0f || !m_Shader || !m_Shader->IsValid()) return source;
		if (!in.Motion.HasHistory || !in.DepthTex || !in.PositionSpecularTex || !in.EntityTex) return source;
		const glm::mat4 viewProj = in.Projection * in.View;
		if (in.Motion.Moved.empty() && viewProj == in.Motion.PreviousViewProjection) return source;   // nothing moved

		const uint32_t w = context.Width, h = context.Height;
		m_Target.Ensure(context.ColorFormat, w, h);

		Params params;
		params.PrevViewProj = in.Motion.PreviousViewProjection;
		params.Reproject = in.Motion.PreviousViewProjection * glm::inverse(viewProj);
		params.Blur = glm::vec4(1.0f / w, 1.0f / h, std::min(config.MotionBlurShutter, 1.0f), kLongestBlur);
		params.Samples = std::clamp(Quality::Scaled(config.MotionBlurSamples, Quality::Get().EffectSamples), 2, 64);
		params.TableMask = UploadTable(in.Motion.Moved);
		m_Params->SetData(&params, sizeof(Params));

		glBindFramebuffer(GL_FRAMEBUFFER, context.Framebuffer);
		glNamedFramebufferTexture(context.Framebuffer, GL_COLOR_ATTACHMENT0, m_Target.Id, 0);
		glNamedFramebufferDrawBuffer(context.Framebuffer, GL_COLOR_ATTACHMENT0);
		glViewport(0, 0, w, h);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_BLEND);
		m_Shader->Bind();
		glBindTextureUnit(0, source);
		glBindTextureUnit(1, in.PositionSpecularTex);
		glBindTextureUnit(2, in.EntityTex);
		glBindTextureUnit(3, in.DepthTex);
		context.DrawFullscreen();
		return m_Target.Id;
	}

}
