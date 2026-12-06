#include "stpch.h"
#include "SkyBaker.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Previews/ImageTransfer.h"
#include "Renderer/WorldSky.h"
#include "Assets/Materials/MaterialGraphCompiler.h"

#include <cstdio>
#include <cstring>

namespace Lunex::VulkanScene {

	VkPipeline SkyBaker::GetPipeline(SceneResources& r, const std::string& code, uint64_t hash) {
		auto it = m_Pipelines.find(hash);
		if (it != m_Pipelines.end()) return it->second;
		if (!m_VS) m_VS = CompileModule(RasterShaderSource("material/preview.vert"), ShaderStage::Vertex, "world_bake.vert");
		char name[64];
		snprintf(name, sizeof(name), "world_bake_%016llx.frag", static_cast<unsigned long long>(hash));
		VkShaderModule fs = CompileModule(RasterShaderSource("material/world_begin.glsl") + code + RasterShaderSource("material/world_end.glsl"),
			ShaderStage::Fragment, name, {}, true);
		VkPipeline pipeline = VK_NULL_HANDLE;
		if (m_VS && fs) {
			PipelineDesc d;
			d.VS = m_VS;
			d.FS = fs;
			d.Colors = { kHDRFormat };
			d.Layout = r.Pipelines.Layout;
			pipeline = CreatePipeline(d);
		}
		DestroyModule(fs);
		m_Pipelines[hash] = pipeline;
		return pipeline;
	}

	bool SkyBaker::Bake(SceneResources& r, const SkyGraph& sky, float time, uint32_t width, uint32_t height, Done done) {
		if (sky.IsEmpty() || !VulkanContext::Get().IsFrameActive()) return false;
		const VkPipeline pipeline = GetPipeline(r, sky.Code, sky.CodeHash);
		if (!pipeline) return false;

		std::vector<glm::vec4> params = sky.Params;
		if (params.empty()) params.resize(1);
		params[0].x = time;
		const VkDescriptorSet paramSet = m_Params.Upload(r, params);
		if (!paramSet) return false;
		VulkanTexture2D* tex[MaterialGraph::kMaxGraphTextures] = {};
		for (size_t i = 0; i < sky.Textures.size() && i < MaterialGraph::kMaxGraphTextures; i++) tex[i] = ToVulkan(sky.Textures[i]);
		const VkDescriptorSet texSet = r.MaterialSets.Get(tex, MaterialGraph::kMaxGraphTextures, false);

		if (!m_Target) m_Target = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(width, height, RHI::TextureFormat::RGBA16F));
		else if (m_Target->GetWidth() != width || m_Target->GetHeight() != height) m_Target->Resize(width, height);

		VkCommandBuffer cmd = VulkanContext::Get().GetCommandBuffer();
		const VkPipelineLayout layout = r.Pipelines.Layout;
		m_Target->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo color = Attachment(m_Target.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
		color.clearValue.color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
		BeginPass(cmd, width, height, &color, 1, nullptr);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		const uint32_t zero = 0;
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &texSet, 0, nullptr);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 1, &paramSet, 1, &zero);
		SetViewport(cmd, 0.0f, 0.0f, width, height);
		const PushData push{ glm::mat4(1.0f), static_cast<int>(width), static_cast<int>(height), 0, 0 };
		vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
		DrawFullscreen(cmd);
		vkCmdEndRendering(cmd);
		m_Target->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

		ReadbackWhenReady(m_Target, 8, [done = std::move(done)](std::vector<uint8_t>&& bytes, uint32_t w, uint32_t h) {
			std::vector<uint16_t> pixels(bytes.size() / sizeof(uint16_t));
			std::memcpy(pixels.data(), bytes.data(), pixels.size() * sizeof(uint16_t));
			done(std::move(pixels), w, h);
		});
		return true;
	}

}
