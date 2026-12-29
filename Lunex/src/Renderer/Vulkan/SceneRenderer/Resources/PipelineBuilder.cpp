#include "stpch.h"
#include "PipelineBuilder.h"

#include "Resources/Mesh/Model.h"
#include "Renderer/Renderer2DVertex.h"
#include "Renderer/Vulkan/GpuVertex.h"
#include "Log/Log.h"

#include <cstddef>

namespace Lunex::VulkanScene {

	namespace {

		void DescribeVertices(VertexInput input, std::vector<VkVertexInputBindingDescription>& bindings, std::vector<VkVertexInputAttributeDescription>& attrs) {
			switch (input) {
				case VertexInput::Mesh:
				case VertexInput::MeshSkinned:
				case VertexInput::MeshWeights:
					bindings.push_back({ 0, sizeof(GpuVertex), VK_VERTEX_INPUT_RATE_VERTEX });
					attrs.push_back({ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(GpuVertex, Position) });
					attrs.push_back({ 1, 0, VK_FORMAT_R16G16B16A16_SNORM, offsetof(GpuVertex, Normal) });
					attrs.push_back({ 2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(GpuVertex, TexCoords) });
					attrs.push_back({ 3, 0, VK_FORMAT_R32_UINT, offsetof(GpuVertex, Tangent) });
					attrs.push_back({ 4, 0, VK_FORMAT_R32_UINT, offsetof(GpuVertex, Bitangent) });
					attrs.push_back({ 8, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(GpuVertex, TexCoords1) });   // 6, 7: bones
					attrs.push_back({ 9, 0, VK_FORMAT_R16G16B16A16_SFLOAT, offsetof(GpuVertex, Color) });
					break;
				case VertexInput::Position:
				case VertexInput::PositionSkinned:
					bindings.push_back({ 0, sizeof(GpuVertex), VK_VERTEX_INPUT_RATE_VERTEX });
					attrs.push_back({ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(GpuVertex, Position) });
					if (input == VertexInput::Position) attrs.push_back({ 9, 0, VK_FORMAT_R16G16B16A16_SFLOAT, offsetof(GpuVertex, Color) });   // (what the wind does to a plant)
					break;
				case VertexInput::Quad:
					bindings.push_back({ 0, sizeof(QuadVertex), VK_VERTEX_INPUT_RATE_VERTEX });
					attrs.push_back({ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(QuadVertex, Position) });
					attrs.push_back({ 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(QuadVertex, Color) });
					attrs.push_back({ 2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(QuadVertex, TexCoord) });
					attrs.push_back({ 3, 0, VK_FORMAT_R32_SFLOAT, offsetof(QuadVertex, TexIndex) });
					attrs.push_back({ 4, 0, VK_FORMAT_R32_SFLOAT, offsetof(QuadVertex, TilingFactor) });
					attrs.push_back({ 5, 0, VK_FORMAT_R32_SINT, offsetof(QuadVertex, EntityID) });
					break;
				case VertexInput::Circle:
					bindings.push_back({ 0, sizeof(CircleVertex), VK_VERTEX_INPUT_RATE_VERTEX });
					attrs.push_back({ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CircleVertex, WorldPosition) });
					attrs.push_back({ 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CircleVertex, LocalPosition) });
					attrs.push_back({ 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(CircleVertex, Color) });
					attrs.push_back({ 3, 0, VK_FORMAT_R32_SFLOAT, offsetof(CircleVertex, Thickness) });
					attrs.push_back({ 4, 0, VK_FORMAT_R32_SFLOAT, offsetof(CircleVertex, Fade) });
					attrs.push_back({ 5, 0, VK_FORMAT_R32_SINT, offsetof(CircleVertex, EntityID) });
					break;
				case VertexInput::Line:
					bindings.push_back({ 0, sizeof(LineVertex), VK_VERTEX_INPUT_RATE_VERTEX });
					attrs.push_back({ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(LineVertex, Position) });
					attrs.push_back({ 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(LineVertex, Color) });
					attrs.push_back({ 2, 0, VK_FORMAT_R32_SINT, offsetof(LineVertex, EntityID) });
					break;
				case VertexInput::Text:
					bindings.push_back({ 0, sizeof(TextVertex), VK_VERTEX_INPUT_RATE_VERTEX });
					attrs.push_back({ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(TextVertex, Position) });
					attrs.push_back({ 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(TextVertex, Color) });
					attrs.push_back({ 2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(TextVertex, TexCoord) });
					attrs.push_back({ 3, 0, VK_FORMAT_R32_SFLOAT, offsetof(TextVertex, TexIndex) });
					attrs.push_back({ 4, 0, VK_FORMAT_R32_SINT, offsetof(TextVertex, EntityID) });
					break;
				case VertexInput::None: break;
			}
			if (input == VertexInput::MeshWeights) {
				bindings.push_back({ 1, sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX });
				attrs.push_back({ 6, 1, VK_FORMAT_R32_SFLOAT, 0 });
			}
			if (input == VertexInput::MeshSkinned || input == VertexInput::PositionSkinned) {
				// 8 influences: ids / weights of 0-3 at 6 / 7, of 4-7 at 10 / 11 (BoneVertex of GpuMeshCache)
				bindings.push_back({ 1, 2 * (sizeof(glm::ivec4) + sizeof(glm::vec4)), VK_VERTEX_INPUT_RATE_VERTEX });
				attrs.push_back({ 6, 1, VK_FORMAT_R32G32B32A32_SINT, 0 });
				attrs.push_back({ 7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, sizeof(glm::ivec4) });
				attrs.push_back({ 10, 1, VK_FORMAT_R32G32B32A32_SINT, sizeof(glm::ivec4) + sizeof(glm::vec4) });
				attrs.push_back({ 11, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 2 * sizeof(glm::ivec4) + sizeof(glm::vec4) });
			}
		}

		VkPipelineColorBlendAttachmentState BlendState(Blend mode, bool isEntity, bool writeEntity) {
			VkPipelineColorBlendAttachmentState b{};
			b.colorWriteMask = isEntity ? (writeEntity ? VK_COLOR_COMPONENT_R_BIT : 0) : 0xF;
			if (isEntity || mode == Blend::None) return b;
			b.blendEnable = VK_TRUE;
			b.colorBlendOp = VK_BLEND_OP_ADD;
			b.alphaBlendOp = VK_BLEND_OP_ADD;
			switch (mode) {
				case Blend::Alpha:
					b.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
					b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
					b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
					b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
					break;
				case Blend::Premultiplied:
					b.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
					b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
					b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
					b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
					break;
				case Blend::AdditiveAlpha:
					b.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
					b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
					b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
					b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
					break;
				case Blend::Additive:
					b.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
					b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
					b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
					b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
					break;
				case Blend::None: break;
			}
			return b;
		}

	}

	VkPipeline CreatePipeline(const PipelineDesc& d) {
		auto& ctx = VulkanContext::Get();
		VkPipelineShaderStageCreateInfo stages[2]{};
		stages[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, d.VS, "main" };
		stages[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, d.FS, "main" };

		std::vector<VkVertexInputBindingDescription> bindings;
		std::vector<VkVertexInputAttributeDescription> attrs;
		DescribeVertices(d.Input, bindings, attrs);
		VkPipelineVertexInputStateCreateInfo vertex{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
		vertex.vertexBindingDescriptionCount = static_cast<uint32_t>(bindings.size());
		vertex.pVertexBindingDescriptions = bindings.data();
		vertex.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrs.size());
		vertex.pVertexAttributeDescriptions = attrs.data();

		VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
		ia.topology = d.Topology;

		// GL clip space: z in [-1, 1] (glm projections) without touching the matrices
		VkPipelineViewportDepthClipControlCreateInfoEXT clip{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT };
		clip.negativeOneToOne = VK_TRUE;
		VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
		vp.viewportCount = 1;
		vp.scissorCount = 1;
		if (ctx.HasDepthClipControl() && d.ClipControl) vp.pNext = &clip;

		VkPipelineRasterizationStateCreateInfo rs{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
		rs.polygonMode = d.Wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
		rs.cullMode = d.Cull;                // double sided like the deferred path (blended glass: two passes)
		// Same rows as GL (positive viewport) but Vulkan's area formula has the opposite sign:
		// GL's counter-clockwise front faces are clockwise here
		rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
		rs.lineWidth = 1.0f;
		if (d.DepthBias) {
			rs.depthBiasEnable = VK_TRUE;
			rs.depthBiasConstantFactor = 1.5f * d.DepthBiasSign;
			rs.depthBiasSlopeFactor = 2.0f * d.DepthBiasSign;
		}
		VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
		ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		VkPipelineDepthStencilStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
		ds.depthTestEnable = d.DepthTest ? VK_TRUE : VK_FALSE;
		ds.depthWriteEnable = d.DepthWrite ? VK_TRUE : VK_FALSE;
		ds.depthCompareOp = d.DepthCompare;

		std::vector<VkPipelineColorBlendAttachmentState> blend(d.Colors.size());
		for (size_t i = 0; i < blend.size(); i++) blend[i] = BlendState(d.BlendMode, d.Colors[i] == kEntityFormat, d.WriteEntity);
		if (d.Blends.size() == blend.size()) blend = d.Blends;
		VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
		cb.attachmentCount = static_cast<uint32_t>(blend.size());
		cb.pAttachments = blend.data();
		std::vector<VkDynamicState> dyn = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
		if (d.DynamicLineWidth) dyn.push_back(VK_DYNAMIC_STATE_LINE_WIDTH);
		VkPipelineDynamicStateCreateInfo dynamic{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
		dynamic.dynamicStateCount = static_cast<uint32_t>(dyn.size());
		dynamic.pDynamicStates = dyn.data();

		VkPipelineRenderingCreateInfo rendering{ VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
		rendering.colorAttachmentCount = static_cast<uint32_t>(d.Colors.size());
		rendering.pColorAttachmentFormats = d.Colors.data();
		rendering.depthAttachmentFormat = d.Depth;

		VkGraphicsPipelineCreateInfo info{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
		info.pNext = &rendering;
		info.stageCount = d.FS ? 2 : 1;
		info.pStages = stages;
		info.pVertexInputState = &vertex;
		info.pInputAssemblyState = &ia;
		info.pViewportState = &vp;
		info.pRasterizationState = &rs;
		info.pMultisampleState = &ms;
		info.pDepthStencilState = &ds;
		info.pColorBlendState = &cb;
		info.pDynamicState = &dynamic;
		info.layout = d.Layout;
		VkPipeline pipeline = VK_NULL_HANDLE;
		if (vkCreateGraphicsPipelines(ctx.GetDevice(), VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS)
			LNX_LOG_ERROR("Vulkan scene renderer: pipeline creation failed");
		return pipeline;
	}

	VkPipeline CreateComputePipeline(VkShaderModule cs, VkPipelineLayout layout) {
		if (!cs || !layout) return VK_NULL_HANDLE;
		VkComputePipelineCreateInfo info{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		info.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, cs, "main" };
		info.layout = layout;
		VkPipeline p = VK_NULL_HANDLE;
		if (vkCreateComputePipelines(VulkanContext::Get().GetDevice(), VK_NULL_HANDLE, 1, &info, nullptr, &p) != VK_SUCCESS) {
			LNX_LOG_ERROR("Vulkan scene renderer: compute pipeline creation failed");
			return VK_NULL_HANDLE;
		}
		return p;
	}

	VkDescriptorSetLayout CreateSetLayout(const VkDescriptorSetLayoutBinding* bindings, uint32_t count) {
		VkDescriptorSetLayoutCreateInfo info{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
		info.bindingCount = count;
		info.pBindings = bindings;
		VkDescriptorSetLayout layout = VK_NULL_HANDLE;
		vkCreateDescriptorSetLayout(VulkanContext::Get().GetDevice(), &info, nullptr, &layout);
		return layout;
	}

	VkDescriptorSetLayout SamplerSetLayout(uint32_t count, bool arrayBinding) {
		std::vector<VkDescriptorSetLayoutBinding> b;
		if (arrayBinding) b.push_back({ 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
		else for (uint32_t i = 0; i < count; i++) b.push_back({ i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
		return CreateSetLayout(b.data(), static_cast<uint32_t>(b.size()));
	}

	VkPipelineLayout CreatePipelineLayout(const std::vector<VkDescriptorSetLayout>& sets, uint32_t pushSize, VkShaderStageFlags pushStages) {
		VkPushConstantRange push{ pushStages, 0, pushSize };
		VkPipelineLayoutCreateInfo info{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
		info.setLayoutCount = static_cast<uint32_t>(sets.size());
		info.pSetLayouts = sets.data();
		info.pushConstantRangeCount = pushSize ? 1 : 0;
		info.pPushConstantRanges = &push;
		VkPipelineLayout layout = VK_NULL_HANDLE;
		vkCreatePipelineLayout(VulkanContext::Get().GetDevice(), &info, nullptr, &layout);
		return layout;
	}

}
