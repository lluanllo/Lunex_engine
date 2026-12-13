#include "stpch.h"
#include "NodePreviewRenderer.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Assets/Materials/MaterialGraphCompiler.h"

#include <algorithm>
#include <cstdio>

namespace Lunex::VulkanScene {

	NodePreviewRenderer& NodePreviewRenderer::Get() {
		static NodePreviewRenderer& s = *new NodePreviewRenderer();   // leaked: outlives static destruction
		return s;
	}

	VkPipeline NodePreviewRenderer::GetPipeline(SceneResources& r, const std::string& code, uint64_t hash) {
		auto it = m_Pipelines.find(hash);
		if (it != m_Pipelines.end()) return it->second;
		if (!m_VS) m_VS = CompileModule(RasterShaderSource("material/preview.vert"), ShaderStage::Vertex, "node_preview.vert");
		char name[64];
		snprintf(name, sizeof(name), "node_preview_%016llx.frag", static_cast<unsigned long long>(hash));
		VkShaderModule fs = CompileModule(RasterShaderSource("material/preview_begin.glsl") + code + RasterShaderSource("material/preview_end.glsl"),
			ShaderStage::Fragment, name, {}, true);
		VkPipeline pipeline = VK_NULL_HANDLE;
		if (m_VS && fs) {
			PipelineDesc d;
			d.VS = m_VS;
			d.FS = fs;
			d.Colors = { kLDRFormat };
			d.Layout = r.Pipelines.Layout;
			pipeline = CreatePipeline(d);
		}
		DestroyModule(fs);
		m_Pipelines[hash] = pipeline;
		return pipeline;
	}

	uint32_t NodePreviewRenderer::Render(SceneResources& r, const void* owner, const std::string& code, uint64_t codeHash, const std::vector<glm::vec4>& params,
		const std::vector<Ref<Texture2D>>& textures, uint32_t count, uint32_t cols, uint32_t tile) {
		const VkPipeline pipeline = GetPipeline(r, code, codeHash);
		if (!pipeline) return 0;
		Atlas& a = m_Atlases[owner];
		const uint32_t rows = (count + cols - 1) / cols;
		const uint32_t W = cols * tile, H = rows * tile;
		if (!a.Image) a.Image = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA8));
		else if (a.Image->GetWidth() != W || a.Image->GetHeight() != H) a.Image->Resize(W, H);
		const VkDescriptorSet paramSet = a.Params.Upload(r, params);
		if (!paramSet) return 0;

		VulkanTexture2D* tex[MaterialGraph::kMaxGraphTextures] = {};
		for (size_t i = 0; i < textures.size() && i < MaterialGraph::kMaxGraphTextures; i++) tex[i] = ToVulkan(textures[i]);
		const VkDescriptorSet texSet = r.MaterialSets.Get(tex, MaterialGraph::kMaxGraphTextures, false);

		VkCommandBuffer cmd = VulkanContext::Get().GetCommandBuffer();
		const VkPipelineLayout layout = r.Pipelines.Layout;
		a.Image->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo color = Attachment(a.Image.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
		color.clearValue.color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
		BeginPass(cmd, W, H, &color, 1, nullptr);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		const uint32_t zero = 0;
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &texSet, 0, nullptr);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 1, &paramSet, 1, &zero);
		for (uint32_t i = 0; i < count; i++) {
			// Tile i at GL row (i / cols): same layout as the GL atlas, read by GetTile
			SetViewport(cmd, static_cast<float>((i % cols) * tile), static_cast<float>((i / cols) * tile), tile, tile);
			const PushData push{ glm::mat4(1.0f), 0, static_cast<int>(i), 0, 0 };
			vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
		}
		vkCmdEndRendering(cmd);
		a.Image->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		return a.Image->GetRendererID();
	}

	void NodePreviewRenderer::Release(const void* owner) {
		auto it = m_Atlases.find(owner);
		if (it == m_Atlases.end()) return;
		it->second.Params.Release();
		m_Atlases.erase(it);
	}

	VulkanTexture2D* NodePreviewRenderer::GetAtlas(const void* owner) const {
		auto it = m_Atlases.find(owner);
		return it == m_Atlases.end() ? nullptr : it->second.Image.get();
	}

}
